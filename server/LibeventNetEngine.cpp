#include "LibeventNetEngine.hpp"

#include "ServerLogger.hpp"

LibeventNetEngine::LibeventNetEngine(onNewConnetion on_new_connection,
									 onLine			on_line,
									 onDisconnect	on_disconnect)
	: on_new_connection_(on_new_connection),
	  on_line_(on_line),
	  on_disconnect_(on_disconnect),
	  server_fd_(-1),
	  ev(nullptr),
	  sig_int(nullptr),
	  sig_term(nullptr)
{
	//инициализация библиотеки TLS(SSL)

	//общая инициализация
	SSL_library_init();
	//загрузка текстов ошибок для получения их осмысленного описания
	SSL_load_error_strings();
	//загрузка алгоритмов шифрования
	OpenSSL_add_all_algorithms();

	//создание контекста для сервера, в который позже загрузим сертификат и ключ
	ssl_ctx_ = SSL_CTX_new(TLS_server_method());

	if (!ssl_ctx_)
	{
		ServerLogger::getInstance().log("FATAL:ssl_ctx_");
		return;
	}

	//загрузка сертификата в конекст(указан путь относительно каталога сборки)
	SSL_CTX_use_certificate_file(ssl_ctx_,
								 "../server/ssl_certificate/server.crt",
								 SSL_FILETYPE_PEM);

	//загрузка ключа в конекст
	SSL_CTX_use_PrivateKey_file(ssl_ctx_,
								"../server/ssl_certificate/server.key",
								SSL_FILETYPE_PEM);

	//создать контекст цикла обработки событий
	base_ = event_base_new();
	if (!base_)
		ServerLogger::getInstance().log("FATAL: event_base_new failed");
}

LibeventNetEngine::~LibeventNetEngine()
{
	//если контекст не nullptr, освобождаем ресурсы по него и обнуляем
	//указатель
	if (base_)
	{
		event_base_free(base_);
		base_ = nullptr;
	}
}

void LibeventNetEngine::startServer(uint16_t port)
{
	server_fd_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

	if (server_fd_ < 0)
	{
		ServerLogger::getInstance().logErrno("socket");
		return;
	}

	//перевод в неблокирующий режим
	if (evutil_make_socket_nonblocking(server_fd_) < 0)
	{
		ServerLogger::getInstance().logErrno("make_socket_nonblocking");
		return;
	}

	int opt = 1;

	if (setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
	{
		ServerLogger::getInstance().logErrno("setsockopt");
		close(server_fd_);
		server_fd_ = -1;

		return;
	}

	sockaddr_in server_addr{};

	server_addr.sin_family = AF_INET;

	server_addr.sin_addr.s_addr = INADDR_ANY;

	server_addr.sin_port = htons(port);

	if (bind(server_fd_,
			 reinterpret_cast<sockaddr*>(&server_addr),
			 sizeof(sockaddr))
		< 0)
	{
		ServerLogger::getInstance().logErrno("bind");
		close(server_fd_);
		server_fd_ = -1;

		return;
	}

	if (listen(server_fd_, 1) < 0)
	{
		ServerLogger::getInstance().logErrno("listen");
		close(server_fd_);
		server_fd_ = -1;
		return;
	}

	//создание события
	/*!
	 * base_ - указатель "менеджера" событий
	 * server_fd_ - серверный дескриптор
	 * EV_READ    - флаг ожидания готовности к чтению
	 * EV_PERSIST - флаг постоянного отслеживания события
	 * accept_cb - колбэк для нового соединения
	 * this - указатель на текущий объект, передаваемый колбэку в качестве
	 * аргумента
	 */
	ev = event_new(base_, server_fd_, EV_READ | EV_PERSIST, accept_cb, this);

	//добавление события для отслеживания; без таймаута - ожидание
	//бесконечное
	if (event_add(ev, NULL) < 0)
	{
		ServerLogger::getInstance().logErrno("event_add");
		return;
	}

	ServerLogger::getInstance().log("Сервер запущен и слушает");

	return;
}

void LibeventNetEngine::run()
{
	//инициализация структур сигналов
	sig_int	 = evsignal_new(base_, SIGINT, sig_cb, this);
	sig_term = evsignal_new(base_, SIGTERM, sig_cb, this);

	//добавление на отслеживание
	if (!sig_int)
	{
		ServerLogger::getInstance().log("evsignal_new");
		return;
	}
	event_add(sig_int, nullptr);

	if (!sig_term)
	{
		ServerLogger::getInstance().log("evsignal_new");
		return;
	}
	event_add(sig_term, nullptr);

	//запуск цикла libevent для обработки событий
	int result = event_base_dispatch(base_);

	//при ошибке
	if (result < 0)
	{
		ServerLogger::getInstance().logErrno("event_base_dispatch error");
	}
	//при отсутствии активных событий
	else if (result == 1)
	{
		// Это не ошибка ОС, поэтому logErrno может выдать "Success" (сбит с
		// толку) Это "логическое" завершение: в базе просто пусто.
		ServerLogger::getInstance().log("Цикл пуст: нет активных событий");
	}
	// result == 0: нормальный выход; вызов event_base_loopbreak в
	// stopServer заставит event_base_dispatch в этом потоке завершиться с
	// возвратом 0
	else
	{
		ServerLogger::getInstance().log("Цикл событий успешно остановлен");
	}
}

void LibeventNetEngine::stopServer()
{
	if (!ev)
		return;

	/*!
	 * остановить текущий цикл событий после завершения текущего события
	 * возвращает 0 при успешной остановке, иначе -1
	 */
	event_base_loopbreak(base_);

	//убрать событие из отслеживаемых
	event_del(ev);

	//осовободить память, выделенную под объект события
	event_free(ev);
	ev = nullptr;

	//освободить память под контекст(один ра при остановке сервера)
	if (ssl_ctx_)
	{
		SSL_CTX_free(ssl_ctx_);
		ssl_ctx_ = nullptr;
	}

	//очистка памяти под событиея-сигналы
	if (sig_int)
	{
		event_del(sig_int);
		event_free(sig_int);
		sig_int = nullptr;
	}

	//очистка памяти под событие-сигнал
	if (sig_term)
	{
		event_del(sig_term);
		event_free(sig_term);
		sig_term = nullptr;
	}

	ServerLogger::getInstance().log("Сервер завершил работу");
}

int LibeventNetEngine::getServerFd() const
{
	return server_fd_;
}

void LibeventNetEngine::closeClient(int fd)
{
	//поиск буфера по дескриптору
	auto it = bufferevents.find(fd);

	if (it == bufferevents.end())
		return;

	struct bufferevent* bev = it->second;

	//удаление пары из отображения
	bufferevents.erase(fd);

	//удаляем буфер из набора
	client_bufferevents_.erase(bev);

	//очистка памяти под буфер
	bufferevent_free(bev);
}

bool LibeventNetEngine::sendToClient(int fd, const std::string& data)
{
	//поиск буфера по дескриптору
	auto it = bufferevents.find(fd);

	if (it == bufferevents.end())
		return false;

	struct bufferevent* bev = it->second;

	//запись данных
	if (bufferevent_write(bev, data.data(), data.size()) < 0)
	{
		ServerLogger::getInstance().logErrno("bufferevent_write");
		return false;
	}
	return true;
}

void LibeventNetEngine::accept_cb(int fd, short flags, void* user_data)
{
	//кастуем user_data к типу класса движка для получения доступа к полям
	auto* engine = static_cast<LibeventNetEngine*>(user_data);

	sockaddr_in client_addr{};

	socklen_t client_addr_len = sizeof(client_addr);

	//получение дескриптора клиента
	int client_fd =
	  accept(fd, reinterpret_cast<sockaddr*>(&client_addr), &client_addr_len);

	if (client_fd < 0)
	{
		ServerLogger::getInstance().logErrno("accept");
		return;
	}

	if (evutil_make_socket_nonblocking(client_fd) < 0)
	{
		ServerLogger::getInstance().logErrno("make_socket_nonblocking");
		return;
	}

	//создание объекта SSL(TLS)
	SSL* ssl = SSL_new(engine->ssl_ctx_);

	//привязка объекта ssl к дескриптору клиента
	SSL_set_fd(ssl, client_fd);

	/*!
	 *  создание буфера c возможностью шифрования
	 *  engine - объект управления событиями
	 *  client_fd - дескриптор клиента
	 *  ssl - указатель на объект ssl, содержащий контекст
	 *  BUFFEREVENT_SSL_ACCEPTING - флаг, предписывающий совершить "рукопожатие"
	 * до отправки BEV_OPT_CLOSE_ON_FREE - флаг, предписывающий автоматически
	 * закрыть дескриптор и удалить объект ssl при очистке буфера
	 */
	struct bufferevent* bev =
	  bufferevent_openssl_socket_new(engine->base_,
									 client_fd,
									 ssl,
									 BUFFEREVENT_SSL_ACCEPTING,
									 BEV_OPT_CLOSE_ON_FREE);

	if (!bev)
	{
		ServerLogger::getInstance().logErrno("bufferevent_openssl_socket_new");
		close(client_fd);
		return;
	}

	//добавление буфера в отображение
	engine->bufferevents[client_fd] = bev;

	/*!
	 * bufferevent_setcb - установить колбэки для буфера
	 * read_cb - колбэк чтения
	 * event_cb - колбэк ошибки/отключения
	 * engine - аргумент, передаваемый в колбэки
	 */
	bufferevent_setcb(bev, read_cb, NULL, event_cb, engine);

	/*!
	 * bufferevent_enable - включить реагирование на события для буфера
	 * bev - буфер
	 * EV_READ | EV_WRITE - флаги событий
	 * 0 - флаги установлены, -1 - ошибка
	 */
	if (bufferevent_enable(bev, EV_READ | EV_WRITE) < 0)
	{
		ServerLogger::getInstance().logErrno("bufferevent_enable");
		return;
	}
}

void LibeventNetEngine::read_cb(bufferevent* bev, void* user_data)
{
	auto* engine = static_cast<LibeventNetEngine*>(user_data);

	//получить дескриптор по буферу
	int fd = bufferevent_getfd(bev);

	//пользовательский буфер, в который копируютя данные при чтении
	std::string data_buf;

	//максимальный размер за одно чтение
	data_buf.resize(1024);

	//количество прочитанных байт
	size_t read_size;

	//пока есть данные для чтения
	while ((read_size = bufferevent_read(bev, data_buf.data(), data_buf.size()))
		   > 0)
	{
		//обрезка до фактического объёма
		data_buf.resize(read_size);
		//пишем в буфер для соответствующего клиента
		engine->client_bufferevents_[bev] += data_buf;
		std::string& line = engine->client_bufferevents_[bev];

		std::size_t pos;

		//поиск завершенных строк для разбиения на сообщения
		while ((pos = line.find('\n')) != std::string::npos)
		{
			std::string message = line.substr(0, pos);
			line.erase(0, pos + 1);

			//если в сообщении не пусто
			if (!message.empty())
				//вызов колбэка обработки сообщения
				engine->on_line_(fd, message);
		}

		//возврат буфера обратно к максимальному размеру для следующей
		//итерации чтения
		data_buf.resize(1024);
	}
}

void LibeventNetEngine::event_cb(bufferevent* bev, short flags, void* user_data)
{
	auto* engine = static_cast<LibeventNetEngine*>(user_data);

	int fd = bufferevent_getfd(bev);

	//при отключении клиента или ошибке(проверяем именно битовую маску через
	//&)
	if (flags & (BEV_EVENT_EOF | BEV_EVENT_ERROR))
	{
		engine->on_disconnect_(fd);
		engine->closeClient(fd);
		return;
	}

	else if (flags & BEV_EVENT_CONNECTED)
	{
		auto ssl = bufferevent_openssl_get_ssl(bev);

		//получить состояние соединения(зашифровано или нет)
		int cipher_state = SSL_is_init_finished(ssl);

		if (cipher_state == 0)
			ServerLogger::getInstance().log("Соединение не зашифровано");
		else
			ServerLogger::getInstance().log("Соединение зашифровано");
		//вызов обработчика нового подключения
		engine->on_new_connection_(fd);
	}
}

void LibeventNetEngine::sig_cb(evutil_socket_t sig, short flag, void* user_data)
{
	auto engine = static_cast<LibeventNetEngine*>(user_data);

	engine->stopServer();
}
