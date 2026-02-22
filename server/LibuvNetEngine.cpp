#include "LibuvNetEngine.hpp"

namespace
{

//структура для передачи контекста в колбэки
struct ClientCtx
{
	LibuvNetEngine* engine;
	int				fd;

	//один объект ssl на клиента
	SSL* ssl = nullptr;

	//«вход» для SSL: туда пишем то, что пришло по сокету
	BIO* rbio = nullptr;

	//выход» от SSL: оттуда читаем и отправляем в сокет через libuv
	BIO* wbio = nullptr;

	//совершено ли рукопожатие
	bool handshake_done = false;
};

//структура запроса для вызова uv_write
struct WriteReq
{
	//запрос на запись
	uv_write_t req;
	//указатель на копию строки
	char*	   buf;
	//длина строки
	size_t	   len;
};
} // namespace

/*!
 * @brief drain_wbio_send - функция забирает данные скопившиеся в wbio и
 * отправляет по сокету
 * @param engine - указатель на объект класса
 * @param stream - поток клиента для использования uv_write
 * @param clctx  - указатель на структуру контекста клиента
 */
static void drain_wbio_send(LibuvNetEngine* engine,
							uv_stream_t*	stream,
							ClientCtx*		clctx)
{
	//проверка есть ли в буфере байты на отправку
	if (BIO_pending(clctx->wbio) <= 0)
		return;

	//запоминаем размер, чтобы создать буфер и прочитать ровно столько
	size_t wbio_len = BIO_pending(clctx->wbio);

	//создаём в куче буфер под зашифрованные данные; он будет жить до вызова
	// write_cb
	char* enc = (char*)malloc(wbio_len);

	//читаем из wbio, опустошая его
	int read_size = BIO_read(clctx->wbio, enc, wbio_len);

	//если прочитать не удалось, освобождаем буфер и выходим
	if (read_size <= 0)
	{
		free(enc);
		return;
	}

	//создаём структуру для асинхронной записи и заполняем её
	WriteReq* wr = new WriteReq;

	wr->buf		 = enc;
	wr->len		 = wbio_len;
	//для доступа к buf и указатьелю на запрос внутри колбэка
	wr->req.data = wr;

	//инициализация буфера типа uv_buf_t для записи
	uv_buf_t uvbuf = uv_buf_init(wr->buf, wr->len);

	uv_write(&wr->req, stream, &uvbuf, 1, LibuvNetEngine::write_cb);
}

void LibuvNetEngine::connect_cb(uv_stream_t* server_stream, int status)
{
	if (status != 0)
	{
		ServerLogger::getInstance().logErrno("connect_cb");
		return;
	}

	//получить объект класса движка
	auto* engine = static_cast<LibuvNetEngine*>(
	  uv_handle_get_data((uv_handle_t*)server_stream));

	//создать "ручку" клиента
	uv_tcp_t* client_handle_ = new uv_tcp_t;
	//привязкать клиента к циклу событий
	uv_tcp_init(engine->loop_, client_handle_);

	//получить дескриптор клиента из его "ручки"
	uv_os_fd_t client_os_fd;

	//принять соединение
	if (uv_accept(server_stream, (uv_stream_t*)client_handle_) != 0)
	{
		ServerLogger::getInstance().logErrno("uv_accept");
		uv_handle_set_data((uv_handle_t*)client_handle_, nullptr);
		//при ошибке закрыть соединение с клиентом
		uv_close((uv_handle_t*)client_handle_, client_close_cb);
		return;
	}

	uv_fileno((uv_handle_t*)client_handle_, &client_os_fd);

	//дескриптор требуется кастовать к int
	int client_fd = static_cast<int>(client_os_fd);

	//инициализация структуры клиентского контекста
	ClientCtx* clctx = new ClientCtx{engine, client_fd};

	//инициализация объекта SSL(TLS)
	clctx->ssl = SSL_new(engine->ssl_ctx_);
	if (!clctx->ssl)
	{
		uv_handle_set_data((uv_handle_t*)client_handle_, nullptr);
		//при ошибке закрыть соединение с клиентом
		uv_close((uv_handle_t*)client_handle_, client_close_cb);
		return;
	}

	//перевод объекта ssl в режим сервера
	SSL_set_accept_state(clctx->ssl);

	//инициализация "виртуальных" каналов ввода/выхода через оперативную
	//память. Вместо реальной работы с сетью, OpenSSL будет брать входящие
	//зашифрованные данные из rbio и складывать исходящие зашифрованные данные
	//в wbio, чтобы позже отправить их вручную.
	clctx->rbio = BIO_new(BIO_s_mem());
	clctx->wbio = BIO_new(BIO_s_mem());

	//подключить созданные буферы к SSL-объекту
	SSL_set_bio(clctx->ssl, clctx->rbio, clctx->wbio);

	//установка указателя на структуру клиентского контекста в клиентскую ручку
	uv_handle_set_data((uv_handle_t*)client_handle_, clctx);
	//добавление пары дескриптор-ручка в набор
	engine->handles.insert(std::make_pair(client_fd, client_handle_));
	//вызов лямбды
	engine->on_new_connection_(client_fd);

	//запуск чтения для клиентской "ручки"
	if (uv_read_start((uv_stream_t*)client_handle_, alloc_cb, read_cb) < 0)
	{
		//при ошибке закрываем соединение
		ServerLogger::getInstance().logErrno("uv_read_start");
		uv_close((uv_handle_t*)client_handle_, client_close_cb);
		return;
	}
}

void LibuvNetEngine::server_close_cb(uv_handle_t* handle)
{
	//достаём с через handle доп аргумент(this) и кастуем к типу серверного
	//движка
	auto engine = static_cast<LibuvNetEngine*>(uv_handle_get_data(handle));
	//удалить "ручку"
	delete reinterpret_cast<uv_tcp_t*>(handle);
	//обнуляем указатель
	engine->server_handle_ = nullptr;
}

void LibuvNetEngine::client_close_cb(uv_handle_t* handle)
{
	//получаем указатель на структуру клиентского контекста и инициализируем
	//нужные поля
	auto clctx = static_cast<ClientCtx*>(uv_handle_get_data(handle));
	if (!clctx)
	{
		//удаление "ручки"
		delete reinterpret_cast<uv_tcp_t*>(handle);
		return;
	}

	if (clctx->ssl)
	{
		//освобождение памяти под объект ssl
		SSL_free(clctx->ssl);
		clctx->ssl	= nullptr;
		clctx->wbio = nullptr;
		clctx->rbio = nullptr;
	}

	//при валидном указателе на контекст заполняем поля
	auto engine	   = clctx->engine;
	int	 client_fd = clctx->fd;

	//удаление буфера из набора
	engine->client_buffers_.erase(handle);

	//удаление "ручки" из набора
	engine->handles.erase(client_fd);

	//удаление структуры контекста
	delete clctx;

	//удаление "ручки"
	delete reinterpret_cast<uv_tcp_t*>(handle);
}

void LibuvNetEngine::alloc_cb(uv_handle_t* handle,
							  size_t	   suggested_size,
							  uv_buf_t*	   buf)
{
	//выделение символьного буфера предпочтительного размера
	buf->base = (char*)malloc(suggested_size);

	if (buf->base == NULL)
	{
		buf->len = 0;
		return;
	}
	buf->len = suggested_size;
}

void LibuvNetEngine::read_cb(uv_stream_t*	 stream,
							 ssize_t		 read_size,
							 const uv_buf_t* buf)
{
	auto clctx =
	  static_cast<ClientCtx*>(uv_handle_get_data((uv_handle_t*)stream));

	//чистим память под буфер
	if (!clctx)
	{
		if (buf->base)
			free(buf->base);
		return;
	}

	auto engine = clctx->engine;
	int	 fd		= clctx->fd;

	if (read_size == 0)
	{
		if (buf->base)
			free(buf->base);
		return;
	}

	//ошибка или EOF — закрытие соединения с клиентом
	if (read_size < 0)
	{
		if (buf->base)
			free(buf->base);
		ServerLogger::getInstance().log(
		  "read_cb: " + std::string(uv_err_name(static_cast<int>(read_size)))
		  + " - " + std::string(uv_strerror(static_cast<int>(read_size)))
		  + "\n");
		engine->on_disconnect_(fd);
		uv_close((uv_handle_t*)stream, client_close_cb);
		return;
	}

	// если read_size > 0, сначала отдаём данные в rbio, потом освободить буфер
	BIO_write(clctx->rbio, buf->base, read_size);
	if (buf->base)
		free(buf->base);

	//если "рукопожатие" ещё не совершено
	if (!clctx->handshake_done)
	{
		//запуск приёма ssl-соединения на стороне сервера
		int ssl_res = SSL_accept(clctx->ssl);
		drain_wbio_send(engine, (uv_stream_t*)stream, clctx);

		//переклчение флага при успешном приёме
		if (ssl_res == 1)
		{
			clctx->handshake_done = true;
			//сброс буфера wbio после "рукопожатия"
			drain_wbio_send(engine, (uv_stream_t*)stream, clctx);
		}

		//получаем код ошибки
		else
		{
			int err_code = SSL_get_error(clctx->ssl, ssl_res);
			//не хватает входящих данных, ожидание следующего колбэка чтения
			if (err_code == SSL_ERROR_WANT_READ)
				return;
			//в wbio есть данные, требующие отправки
			else if (err_code == SSL_ERROR_WANT_WRITE)
			{
				drain_wbio_send(engine, (uv_stream_t*)stream, clctx);
				return;
			}
			//иначе ошибка ssl, закрываем соедиение
			engine->on_disconnect_(fd);
			//закрыть соединение
			uv_close((uv_handle_t*)stream, client_close_cb);
			return;
		}
	}

	//если "рукопожатие" есть
	//буфер для расшифрованных данных
	char plain[4096];
	int	 r_size;
	//пока есть данные для расшифровки
	/*!
	 * SSL_read - берет зашифрованные данные (из сокета или из вашего rbio),
	 * проверяет их целостность и подлинность. Расшифровывает их. Копирует
	 * понятный текст в буфер
	 * */
	while ((r_size = SSL_read(clctx->ssl, plain, sizeof(plain))) > 0)
	{
		std::string data_buf(plain, r_size);
		engine->client_buffers_[(uv_handle_t*)stream] += data_buf;

		std::string line = engine->client_buffers_[(uv_handle_t*)stream];
		std::size_t pos;
		while ((pos = line.find('\n')) != std::string::npos)
		{
			std::string message = line.substr(0, pos);
			line.erase(0, pos + 1);

			if (!message.empty())
				engine->on_line_(fd, message);
		}
		//запись остатка строки для следующей итерации
		engine->client_buffers_[(uv_handle_t*)stream] = line;
	}

	//если ничего не прочитано или ошибка
	if (r_size <= 0)
	{
		int err_code = SSL_get_error(clctx->ssl, r_size);
		//не хватает входящих данных, ожидание следующего колбэка чтения
		if (err_code == SSL_ERROR_WANT_READ)
			return;
		//в wbio есть данные, требующие отправки
		else if (err_code == SSL_ERROR_WANT_WRITE)
		{
			drain_wbio_send(engine, (uv_stream_t*)stream, clctx);
			return;
		}
		else if (err_code == SSL_ERROR_ZERO_RETURN)
		{
			// Клиент прислал close_notify — отправим свой
			SSL_shutdown(clctx->ssl);

			//отправить данные из wbio (серверный close_notify)
			drain_wbio_send(engine, (uv_stream_t*)stream, clctx);

			//закрываем соединение
			engine->on_disconnect_(fd);
			uv_close((uv_handle_t*)stream, client_close_cb);
			return;
		}
		else
		{
			//иначе ошибка ssl, закрываем соединение
			engine->on_disconnect_(fd);
			//закрыть соединение
			uv_close((uv_handle_t*)stream, client_close_cb);
			return;
		}
	}
}

void LibuvNetEngine::write_cb(uv_write_t* request, int status)
{
	//достаём структуру из запроса
	WriteReq* wr = static_cast<WriteReq*>(request->data);

	//очищаем ресурсы буфера и удаляем указатель
	if (wr->buf)
		free(wr->buf);
	delete wr;

	//логируем ошибку записи
	if (status < 0)
		ServerLogger::getInstance().log(
		  "write_cb: " + std::string(uv_err_name(status)) + " - "
		  + std::string(uv_strerror(status)) + "\n");
}

void LibuvNetEngine::signal_cb(uv_signal_t* handle, int signum)
{
	(void)signum;
	auto* engine =
	  static_cast<LibuvNetEngine*>(uv_handle_get_data((uv_handle_t*)handle));
	ServerLogger::getInstance().log("Получен сигнал " + std::to_string(signum)
									+ ", остановка сервера...\n");
	engine->stopServer();
}

void LibuvNetEngine::signal_close_cb(uv_handle_t* handle)
{
	//удаление сигнальной "ручки"
	delete reinterpret_cast<uv_signal_t*>(handle);
}

LibuvNetEngine::LibuvNetEngine(onNewConnetion on_new_connection,
							   onLine		  on_line,
							   onDisconnect	  on_disconnect)
	: on_new_connection_(on_new_connection),
	  on_line_(on_line),
	  on_disconnect_(on_disconnect),
	  loop_(nullptr),
	  server_handle_(nullptr),
	  ssl_ctx_(nullptr),
	  sigint_handle_(nullptr),
	  sigterm_handle_(nullptr)
{
	loop_ = new uv_loop_t;
	//инициализация объекта "петли", заполнение начальными значениями,
	//связывание с ядром ОС
	if (uv_loop_init(loop_) < 0)
		ServerLogger::getInstance().logErrno("uv_loop_init");
}

LibuvNetEngine::~LibuvNetEngine() {}

void LibuvNetEngine::startServer(uint16_t port)
{
	server_handle_ = new uv_tcp_t;

	//привязка "ручки" к циклу событий
	uv_tcp_init(loop_, server_handle_);

	if (!ssl_ctx_)
	{
		//загрузка текстов ошибок для получения их осмысленного описания
		SSL_load_error_strings();
		//загрузка алгоритмов шифрования
		OpenSSL_add_all_algorithms();

		//инициализация контекста SSL
		ssl_ctx_ = SSL_CTX_new(TLS_server_method());

		//загрузка сертификата в конекст(указан путь относительно каталога
		//сборки)
		SSL_CTX_use_certificate_file(ssl_ctx_,
									 "../server/ssl_certificate/server.crt",
									 SSL_FILETYPE_PEM);

		//загрузка ключа в конекст
		SSL_CTX_use_PrivateKey_file(ssl_ctx_,
									"../server/ssl_certificate/server.key",
									SSL_FILETYPE_PEM);

		//перед запуском проверяем подходят ли друг другу загруженный сертификат
		//и закрытый ключ
		if (!SSL_CTX_check_private_key(ssl_ctx_))
		{
			ServerLogger::getInstance().log(
			  "Закрытый ключ не соответствует сертификату");
			return;
		}
	}

	uv_handle_set_data((uv_handle_t*)server_handle_, this);

	sockaddr_in server_addr{};

	server_addr.sin_family		= AF_INET;
	server_addr.sin_addr.s_addr = INADDR_ANY;
	server_addr.sin_port		= htons(port);

	//привязка "ручки" адресу и порту
	if (uv_tcp_bind(server_handle_,
					reinterpret_cast<sockaddr*>(&server_addr),
					0)
		< 0)
	{
		ServerLogger::getInstance().logErrno("uv_tcp_bind");
		return;
	}

	/*!
	 * запуск режима прослушивания
	 * (uv_stream_t*)server_handle_ - кастование uv_tcp_t в типу обстрактного
	 * потока
	 * SOMAXCONN - максимальное количество соединений, которые ядро
	 * ​​может поставить в очередь(остальным
	 * будет отказано в соединении сразу) connect_cb - колбэк, срабатывающий при
	 * новом соединеии
	 */
	if (uv_listen((uv_stream_t*)server_handle_, SOMAXCONN, connect_cb) < 0)
	{
		ServerLogger::getInstance().logErrno("uv_listen");
		return;
	}

	ServerLogger::getInstance().log("Сервер запущен и слушает");

	sigint_handle_ = new uv_signal_t;
	//привязка обработчика сигнала SIGINT к циклу событий
	uv_signal_init(loop_, sigint_handle_);
	uv_handle_set_data((uv_handle_t*)sigint_handle_, this);

	//запуск отслеживания сигнала
	if (uv_signal_start(sigint_handle_, signal_cb, SIGINT) != 0)
	{
		ServerLogger::getInstance().logErrno("uv_signal_start SIGINT");
		delete sigint_handle_;
		sigint_handle_ = nullptr;
	}

	// аналогично для SIGTERM
	sigterm_handle_ = new uv_signal_t;
	uv_signal_init(loop_, sigterm_handle_);
	uv_handle_set_data((uv_handle_t*)sigterm_handle_, this);
	if (uv_signal_start(sigterm_handle_, signal_cb, SIGTERM) != 0)
	{
		ServerLogger::getInstance().logErrno("uv_signal_start SIGTERM");
		delete sigterm_handle_;
		sigterm_handle_ = nullptr;
	}

	return;
}

void LibuvNetEngine::run()
{
	//запуск цикла обработки событий
	uv_run(loop_, UV_RUN_DEFAULT);
	ServerLogger::getInstance().log("Цикл событий успешно остановлен");
}

void LibuvNetEngine::stopServer()
{
	if (!server_handle_)
		return;

	// остановка обработки сигналов
	if (sigint_handle_)
	{
		uv_signal_stop(sigint_handle_);
		uv_close((uv_handle_t*)sigint_handle_, signal_close_cb);
		sigint_handle_ = nullptr;
	}
	if (sigterm_handle_)
	{
		uv_signal_stop(sigterm_handle_);
		uv_close((uv_handle_t*)sigterm_handle_, signal_close_cb);
		sigterm_handle_ = nullptr;
	}

	//остановка цикла событий
	uv_stop(loop_);
	//добавление в колбэк "ручке" указатель на объект текущего класса в качестве
	//доп. аргумента
	uv_handle_set_data((uv_handle_t*)server_handle_, this);
	//закрыть серверную "ручку" и вызвать колбэк закрытия
	uv_close((uv_handle_t*)server_handle_, server_close_cb);

	//освобождение памяти под контекст ssl
	if (ssl_ctx_)
		SSL_CTX_free(ssl_ctx_);
}

int LibuvNetEngine::getServerFd() const
{
	return 0;
}

void LibuvNetEngine::closeClient(int fd)
{
	ServerLogger::getInstance().log("closeClient fd=" + std::to_string(fd)
									+ "\n");
	//поиск пары
	auto it = handles.find(fd);

	if (it == handles.end())
		return;

	//инициализация "ручки"
	uv_tcp_t* handle = it->second;

	on_disconnect_(fd);

	uv_close((uv_handle_t*)handle, client_close_cb);
}

bool LibuvNetEngine::sendToClient(int fd, const std::string& data)
{
	//поиск пары
	auto it = handles.find(fd);

	if (it == handles.end())
		return false;

	//инициализация "ручки"
	uv_tcp_t* handle = it->second;

	ClientCtx* clctx =
	  static_cast<ClientCtx*>(uv_handle_get_data((uv_handle_t*)handle));

	SSL* ssl		= clctx->ssl;
	int	 write_size = SSL_write(ssl, data.data(), data.size());

	//проверка результата чтения SSL
	if (write_size <= 0)
	{
		int ssl_err = SSL_get_error(ssl, write_size);
		ServerLogger::getInstance().log(
		  "SSL_write failed for fd=" + std::to_string(fd)
		  + " ssl_err=" + std::to_string(ssl_err)
		  + " handshake_done=" + std::to_string(clctx->handshake_done) + "\n");
		return false;
		//		ServerLogger::getInstance().log("SSL_write failed\n");
		//		return false;
	}

	if (BIO_pending(clctx->wbio) <= 0)
		return true;

	size_t wbio_len = BIO_pending(clctx->wbio);
	char*  enc		= (char*)malloc(wbio_len);

	//чтение зашифрованных данных из буфера
	BIO_read(clctx->wbio, enc, wbio_len);

	//экземпляр структуры запроса
	WriteReq* wr = new WriteReq;

	//игициализация полей(буфер, длина буфера, строка запроса)
	wr->buf		 = enc;
	wr->len		 = wbio_len;
	wr->req.data = wr;

	//инициализация буфера типа uv_buf_t для записи
	uv_buf_t uvbuf = uv_buf_init(wr->buf, wr->len);

	if (uv_write(&wr->req, (uv_stream_t*)handle, &uvbuf, 1, write_cb) != 0)
	{
		free(wr->buf);
		delete wr;
		ServerLogger::getInstance().log("uv_write");
		return false;
	}
	return true;
}
