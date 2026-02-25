#include "AsioNetEngine.hpp"

AsioNetEngine::AsioNetEngine(onNewConnetion on_new_connection,
							 onLine			on_line,
							 onDisconnect	on_disconnect)
	: on_new_connection_(on_new_connection),
	  on_line_(on_line),
	  on_disconnect_(on_disconnect)
{
	//инициализация цикла событий
	io_context_ = std::make_unique<boost::asio::io_context>();

	//инициализация контекста ssl
	ssl_ctx_ = std::make_unique<ssl::context>(ssl::context::tls_server);

	/*! установка опций для контекста
	 *  default_workarounds - совместимости с различными старыми или
	 *  некорректными реализациями SSL
	 * no_sslv2/no_sslv3 - отключить старые протоколы ssl
	 * single_dh_use - использовать алгоритм создания временных ключей
	 * шифрования при кадом новом "рукопожатии"*/

	ssl_ctx_->set_options(ssl::context::default_workarounds
						  | ssl::context::no_sslv2 | ssl::context::no_sslv3
						  | ssl::context::single_dh_use);

	ssl_ctx_->use_certificate_chain_file(
	  "../server/ssl_certificate/server.crt");

	ssl_ctx_->use_private_key_file("../server/ssl_certificate/server.key",
								   ssl::context::pem);
}

AsioNetEngine::~AsioNetEngine() {}

void AsioNetEngine::startServer(uint16_t port)
{
	//объект для получения и обработки ошибок; содержит код и контекст ошибки
	boost::system::error_code ec;

	/*! точка, на каком интерфейсе и порту принимать соединения
	 *  tcp::v4() - семейство протоколов IPv4
	 *  внутри по сути то же, что и sockaddr_in
	 */
	tcp::endpoint endpoint(tcp::v4(), port);

	//инициализация серверного сокета с привязкой его к контексту
	//ссылаемся на значение, которое лежит по указателю
	acceptor_ = std::make_unique<tcp::acceptor>(*io_context_);

	//открытие сокета на приём соединений, указываем протокол к которому его
	//привязываем(в данном случае IPv4 TCP)
	acceptor_->open(endpoint.protocol(), ec);

	//если ec == true - ошибка
	if (ec)
	{
		ServerLogger::getInstance().logErrno("open: " + ec.message() + "\n");
		return;
	}

	//опция, позволяющая переиспользовать порт повторно
	acceptor_->set_option(tcp::acceptor::reuse_address(true), ec);
	if (ec)
	{
		ServerLogger::getInstance().logErrno("set_option: " + ec.message()
											 + "\n");
		return;
	}

	//привязать сокет на указанный адрес и порт
	acceptor_->bind(endpoint, ec);
	if (ec)
	{
		ServerLogger::getInstance().logErrno("bind: " + ec.message() + "\n");
		return;
	}

	//запустить прослушивание с макимальным размером очереди ожидания(типа
	// SOMAXCON)
	acceptor_->listen(tcp::acceptor::max_listen_connections, ec);
	if (ec)
	{
		ServerLogger::getInstance().logErrno("listen: " + ec.message() + "\n");
		return;
	}

	//регистрация обработчиков сигналов
	signals_ =
	  std::make_unique<boost::asio::signal_set>(*io_context_, SIGINT, SIGTERM);
	//асинхронное ожидание сигнала; колбэк вызывается в том же потоке, где
	//крутится цикл событий
	signals_->async_wait(
	  [this](const boost::system::error_code& ec, int sig_num) {
		  if (!ec)
		  {
			  ServerLogger::getInstance().log("Получен сигнал "
											  + std::to_string(sig_num)
											  + ", остановка сервера...\n");
			  stopServer();
		  }
	  });

	ServerLogger::getInstance().log("Сервер запущен и слушает");

	startAccept();

	return;
}

void AsioNetEngine::run()
{
	//запуск цикла событий в потоке
	io_context_->run();
}

void AsioNetEngine::stopServer()
{
	if (signals_)
	{
		boost::system::error_code ec;
		//остановка обработчиков сигналов
		signals_->cancel(ec);
	}
	//закрытие всех клиентских сокетов
	for (auto& [fd, socket] : client_sockets_)
		socket->lowest_layer().close();

	client_sockets_.clear();
	clients_buffers_.clear();

	//остановка приёма соединений
	acceptor_->close();
	//остановка цикла событий
	io_context_->stop();

	ServerLogger::getInstance().log("Сервер завершил работу");
}

int AsioNetEngine::getServerFd() const
{
	return 0;
}

void AsioNetEngine::closeClient(int fd)
{
	//поиск сокета по дескриптору
	auto it = client_sockets_.find(fd);

	if (it == client_sockets_.end())
		return;

	//указатель на сокет
	auto socket = it->second;

	boost::system::error_code ec;

	//закрыть соединение на отправку и приём; обрыв соединения на уровне tcp,
	//минуя уровень ssl(close_notify не отправляется)
	socket->lowest_layer().shutdown(tcp::socket::shutdown_both, ec);
	//закрыть сокет клиента
	socket->lowest_layer().close();
	client_sockets_.erase(fd);
	clients_buffers_.erase(fd);
}

bool AsioNetEngine::sendToClient(int fd, const std::string& data)
{
	//поиск сокета по дескриптору
	auto it = client_sockets_.find(fd);

	if (it == client_sockets_.end())
		return false;

	//указатель на сокет
	auto socket = it->second;

	//копия данных, живущая до завершения async_write
	auto msg = std::make_shared<std::string>(data);

	boost::asio::async_write(
	  *socket,
	  boost::asio::buffer(*msg),
	  [this, socket, msg](const boost::system::error_code& ec,
						  std::size_t /*bytes_transferred*/) {
		  if (ec)
		  {
			  ServerLogger::getInstance().logErrno(
				"async_write: " + ec.message() + "\n");

			  int fd = socket->lowest_layer().native_handle();
			  on_disconnect_(fd);
			  closeClient(fd);
		  }
	  });

	//запись успешно поставлена в очередь
	return true;
}

void AsioNetEngine::startAccept()
{
	//инциализация клиентского сокета; он уже валидный, но не подключен
	auto socket = std::make_shared<tcp::socket>(*io_context_);

	//запуск асинхронной обработки новых подключений
	acceptor_->async_accept(
	  *socket,
	  [this, socket](const boost::system::error_code& ec) {
		  //если ошибок нет
		  if (!ec)
		  {
			  /*! передача владения соединением от TCP сокета к SSL обёртке
			   * std::move(*socket) - перемещение tcp сокета
			   * ssl_ctx_ - контекст с ключами и сертификатами*/
			  auto ssl_socket =
				std::make_shared<SslSocket>(std::move(*socket), *ssl_ctx_);
			  /*! асинхронное "рукопожатие" на стороне сервера
			   * ssl::stream_base::server - роль стороны в процессе(сервер)
			   * колбэк, вызываемый при завершении*/
			  ssl_socket->async_handshake(
				ssl::stream_base::server,
				[this, ssl_socket](const boost::system::error_code& ec_hs) {
					//если нет ошибок при "рукопожатии"
					if (!ec_hs)
					{
						// lowest_layer - получить ссылку на самый нижний объект
						// в стеке(tcp::socket), взять его дескриптор
						int fd = ssl_socket->lowest_layer().native_handle();
						//добавить пару в контейнер
						client_sockets_.insert(std::make_pair(fd, ssl_socket));
						//добавление пустого буфера для клиента
						clients_buffers_[fd];
						//вызов обработчика нового клиента
						on_new_connection_(fd);
						//запуск асинхронного чтения для этого клиента, но через
						// ssl сокет
						startRead(ssl_socket);
					}

					else
					{
						ServerLogger::getInstance().logErrno(
						  "async_accept: " + ec_hs.message() + "\n");
					}
				});
		  }
		  //ждать следующего клиента
		  startAccept();
	  });
}

void AsioNetEngine::startRead(const std::shared_ptr<SslSocket>& socket)
{
	//буфер должен жить дольше, чем один вызов startRead: после выхода
	//из
	// startRead локальный buffer уничтожается, а асинхронное чтение ещё
	// может
	//обращаться к нему в лямбде

	int fd = socket->lowest_layer().native_handle();

	//получение доступа к буферу по ссылке, чтобы отдать в
	// async_read_until
	boost::asio::streambuf& buffer = clients_buffers_[fd];

	//колбэк(лямбда) получает в аргументы код ошибки и количество
	//прочитанных байт
	boost::asio::async_read_until(
	  *socket,
	  buffer,
	  '\n',
	  [this, socket](const boost::system::error_code& ec,
					 std::size_t /*bytes_transferred*/) {
		  int fd = socket->lowest_layer().native_handle();

		  if (!ec)
		  {
			  boost::asio::streambuf& buffer = clients_buffers_[fd];

			  //помещаем данные буфера в поток ввода
			  std::istream is(&buffer);
			  std::string  line;
			  //чтение из потока в строку до символа (\n) или до конца
			  //потока; из потока строка убирается
			  std::getline(is, line);

			  if (!line.empty())
				  on_line_(fd, line);

			  //рекурсивный запуск чтения
			  startRead(socket);
		  }
		  else
		  {
			  ServerLogger::getInstance().logErrno(
				"async_read_until: " + ec.message() + "\n");

			  //при ошибке закрыть соедиение с клиентом и убрать пары из
			  //соответствующих контейнеров
			  on_disconnect_(fd);
			  closeClient(fd);
		  }
	  });
}
