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

	//сохранить значение низкоуровнего сокета(автоматически выставляется в
	//неблокирующий режим при асинхронных вызывах)
	server_fd_ = acceptor_->native_handle();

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

	// startAccept();

	return;
}

void AsioNetEngine::run()
{
	//запуск цикла событий в потоке
	io_context_->run();
}

void AsioNetEngine::runWorker(int ipc_fd)
{
	// WARNING : слудует обязательно уведомить io_context о том, что мы в
	// дочернем процессе, иначе сервер зависнет на первой же обработке
	io_context_->notify_fork(boost::asio::io_context::fork_child);

	//если дескриптор валидный
	if (ipc_fd >= 0)
		//режим мастер + воркер : приём только по IPC
		startReceivingFds(ipc_fd);
	else
	{
		//иначе 1 процесс и приём на порту
		startAccept();
		run();
	}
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
	return server_fd_;
}

void AsioNetEngine::closeClient(int fd)
{
	//поиск tcp сокета
	auto it = client_sockets_.find(fd);

	if (it != client_sockets_.end())
	{
		//указатель на сокет
		auto socket = it->second;

		boost::system::error_code ec;

		//закрыть соединение на отправку и приём; обрыв соединения на уровне
		// tcp, минуя уровень ssl(close_notify не отправляется)
		socket->lowest_layer().shutdown(tcp::socket::shutdown_both, ec);
		//закрыть сокет клиента
		socket->lowest_layer().close();
		client_sockets_.erase(fd);
		clients_buffers_.erase(fd);
		return;
	}

	//поиск Websocket
	auto ws_it = ws_clients_.find(fd);
	if (ws_it != ws_clients_.end())
	{
		auto ws = ws_it->second;

		beast::error_code ec;
		//закрытие соединения Websocket, отправка Close Frame
		ws->close(ws::close_code::normal, ec);
		ws_clients_.erase(fd);
		return;
	}
}

bool AsioNetEngine::sendToClient(int fd, const std::string& data)
{
	//поиск сокета по дескриптору
	auto it = client_sockets_.find(fd);

	// tcp/ssl сокет
	if (it != client_sockets_.end())
	{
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

		return true;
	}

	//если Websocket
	auto ws_it = ws_clients_.find(fd);

	if (ws_it != ws_clients_.end())
	{
		auto ws = ws_it->second;

		//вставка данных в очередь
		write_queues[fd].push(data);

		//проверяем идёт ли уже асинхронная запись, если да - выход
		if (ws_write_in_progress_[fd])
			return true;

		//иначе запускаем запись для клиента
		ws_write_in_progress_[fd] = true;

		//забираем пачку данных с начала очереди
		auto msg = std::make_shared<std::string>(write_queues[fd].front());
		doNextWsWrite(fd, ws);

		return true;
	}
	//ни одного типа сокета не обнаружено
	return false;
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

						// после SSL‑рукопожатия первый HTTP‑запрос читается
						// через Beast (http::async_read)
						handleFirstRequest(ssl_socket);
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
			  // startRead(socket);
			  startHttpRead(socket);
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

void AsioNetEngine::startHttpRead(const std::shared_ptr<SslSocket>& socket)
{
	int fd = socket->lowest_layer().native_handle();

	boost::asio::streambuf& buffer = clients_buffers_[fd];

	//чтение http запроса + заголовки, без тела
	boost::asio::async_read_until(
	  *socket,
	  buffer,
	  "\r\n\r\n",
	  [this, socket](const boost::system::error_code& ec,
					 std::size_t /*bytes_transferred*/) {
		  int fd = socket->lowest_layer().native_handle();

		  if (!ec)
		  {
			  boost::asio::streambuf& buffer = clients_buffers_[fd];

			  //объект входного потока для чтения из указанного буфера
			  std::istream is(&buffer);
			  //строка запроса(может быть вида GET /ping HTTP/1.1\r\n)
			  std::string  request_line;

			  //чтение данных из потока до \n
			  std::getline(is, request_line);

			  //удалить в конце \r
			  if (!request_line.empty() && request_line.back() == '\r')
				  request_line.pop_back();

			  std::istringstream rl(request_line);

			  //компоненты, содержащие информацию о методе, цели запроса, версии
			  //протокола
			  std::string method;
			  std::string target;
			  std::string version;

			  //заполнение компонент, путём извлечения данных строки из
			  //потока(пробел - разделитель)
			  rl >> method >> target >> version;

			  //данные заголовков; имя заголовка — ключ, значение — строка
			  //после ':'
			  std::map<std::string, std::string> headers;

			  //разбор заголовков; идут после первой строки в запросе могут
			  //иметь вид:
			  // Host: localhost:5000\r\n
			  // User-Agent:
			  // curl/7.68.0\r\n
			  // Accept: */*\r\n\r\n

			  std::string header_line;

			  while (std::getline(is, header_line))
			  {
				  if (!header_line.empty() && header_line.back() == '\r')
					  header_line.pop_back();

				  // дошли до пустой строки - конец блока заголовков
				  if (header_line.empty())
					  break;

				  //позиция ':'
				  std::size_t delim = header_line.find(':');

				  if (delim == std::string::npos)
					  continue;

				  //имя заголовка
				  std::string name	= header_line.substr(0, delim);
				  //значение заголовка после ':'
				  std::string value = header_line.substr(delim + 1);

				  // обрезка пробелов
				  while (!name.empty()
						 && (name.back() == ' ' || name.back() == '\t'))
					  name.pop_back();

				  while (!value.empty()
						 && (value.front() == ' ' || value.front() == '\t'))
					  value.erase(0, 1);

				  //приведение имени заголовка к нижнему регистру
				  for (auto& ch : name)
					  ch = static_cast<char>(
						std::tolower(static_cast<unsigned char>(ch)));

				  headers[name] = value;
			  }

			  //длина тела в байтах
			  std::size_t content_length = 0;

			  //флаг на некорректную длину тела
			  bool content_length_invalid = false;

			  //поиск по именам заголовков
			  auto it = headers.find("content-length");
			  if (it != headers.end())
			  {
				  //если ключ найден, получаем длину значения в байтах
				  try
				  {
					  content_length =
						static_cast<std::size_t>(std::stoul(it->second));
				  }
				  //заголовок отсутствует, обработка исключения
				  catch (const std::exception& e)
				  {
					  content_length		 = 0;
					  content_length_invalid = true;

					  ServerLogger::getInstance().logErrno(
						"Content-Length invalid: " + std::string(e.what())
						+ "\n");
				  }
			  }

			  auto body = std::make_shared<std::string>();

			  //если тело запроса не пустое
			  if (content_length > 0 && !content_length_invalid)
			  {
				  body->resize(content_length);

				  //чтение из буфера content_length байт
				  is.read(&body->at(0), content_length);

				  //реально прочитанное количество байт тела
				  std::streamsize got = is.gcount();

				  //если прочитано меньше ожидаемой длины
				  if (got < static_cast<std::streamsize>(content_length))
				  {
					  //обрезаем строку под тело до реального размера
					  body->resize(static_cast<std::size_t>(got));

					  //отстаток чтения
					  std::size_t need_more =
						content_length - static_cast<std::size_t>(got);

					  //асинхронно дочитать тело до конца и отправить ответ
					  boost::asio::async_read(
						*socket,
						buffer,
						boost::asio::transfer_exactly(need_more),
						[this, socket, body, need_more, got, method, target](
						  const boost::system::error_code& ec,
						  std::size_t) {
							//при ошибке закрыть соединение
							if (ec)
							{
								ServerLogger::getInstance().logErrno(
								  "async_read body: " + ec.message() + "\n");
								int fd_in =
								  socket->lowest_layer().native_handle();
								on_disconnect_(fd_in);
								closeClient(fd_in);
								return;
							}
							int fd = socket->lowest_layer().native_handle();
							boost::asio::streambuf& buf = clients_buffers_[fd];

							//расширение размера под тело (прочитано + осталось)
							body->resize(static_cast<std::size_t>(got)
										 + need_more);
							std::istream is2(&buf);

							//дописываем остаток need_more в строку  body,
							//начиная с символа на позиции got
							is2.read(&(*body)[got], need_more);

							//формирование ответа - тело + статус
							auto [status_line, response_body] =
							  buildHttpResponse(method, target, *body);

							//формирование полного HTTP ответа
							//длина тела в байтах передается в заголовке ответа
							std::size_t resp_len = response_body.size();

							auto response = std::make_shared<std::string>();

							std::ostringstream resp;

							//запись в поток частей ответа
							resp << status_line
								 << "Content-Type: application/json\r\n"
								 << "Content-Length: " << resp_len << "\r\n"
								 << "Connection: close\r\n"
								 << "\r\n"
								 << response_body;
							//копирование строки из потока в строку, которым
							//владеет умный указатель
							*response = resp.str();

							//асинхронная запись ответа и закрытие соединения
							boost::asio::async_write(
							  *socket,
							  boost::asio::buffer(*response),
							  [this, socket, response](
								const boost::system::error_code& write_ec,
								std::size_t) {
								  boost::system::error_code ignore_ec;
								  socket->lowest_layer().shutdown(
									tcp::socket::shutdown_both,
									ignore_ec);

								  int fd =
									socket->lowest_layer().native_handle();
								  socket->lowest_layer().close(ignore_ec);
								  client_sockets_.erase(fd);
								  clients_buffers_.erase(fd);
							  });
						});
					  return;
				  }
			  }

			  // формирование ответа — тело + статус (когда тело уже полное или
			  // пустое)
			  auto [status_line, response_body] =
				buildHttpResponse(method, target, body->empty() ? "" : *body);

			  // формирование полного HTTP ответа
			  std::size_t		 resp_len = response_body.size();
			  auto				 response = std::make_shared<std::string>();
			  std::ostringstream resp;
			  resp << status_line << "Content-Type: application/json\r\n"
				   << "Content-Length: " << resp_len << "\r\n"
				   << "Connection: close\r\n"
				   << "\r\n"
				   << response_body;
			  *response = resp.str();

			  boost::asio::async_write(
				*socket,
				boost::asio::buffer(*response),
				[this, socket, response](
				  const boost::system::error_code& write_ec,
				  std::size_t) {
					boost::system::error_code ignore_ec;
					socket->lowest_layer().shutdown(tcp::socket::shutdown_both,
													ignore_ec);
					int fd = socket->lowest_layer().native_handle();
					socket->lowest_layer().close(ignore_ec);
					client_sockets_.erase(fd);
					clients_buffers_.erase(fd);
				});
		  }
		  else
		  {
			  ServerLogger::getInstance().logErrno(
				"async_read_until: " + ec.message() + "\n");
			  on_disconnect_(fd);
			  closeClient(fd);
		  }
	  });
}

std::pair<std::string, std::string> AsioNetEngine::buildHttpResponse(
  const std::string& method, const std::string& target, const std::string& body)
{
	//разделить URI на адрес ресурса и список параметров запроса
	std::string path = target;
	std::string query;

	auto query_pos = target.find('?');

	if (query_pos != std::string::npos)
	{
		path  = target.substr(0, query_pos);
		query = target.substr(query_pos + 1);
	}

	// при запросе GET /ping
	if (method == "GET" && target == "/ping")
		return {"HTTP/1.1 200 OK\r\n", R"({"status":"ok"})"};

	// при запросе POST /api/login
	if (method == "POST" && target == "/api/login")
	{
		std::string nickname;
		try
		{
			//парсинг тела запроса
			auto jsn = nlohmann::json::parse(body);
			//если отсутствует поле nickname или его значение не строка
			if (!jsn.contains("nickname") || !jsn["nickname"].is_string())
				return {"HTTP/1.1 400 Bad Request\r\n",
						R"({"error":"nickname required"})"};

			//сохраняем значение имени/ника
			nickname = jsn["nickname"].get<std::string>();

			//если значение пустое
			if (nickname.empty())
				return {"HTTP/1.1 400 Bad Request\r\n",
						R"({"error":"nickname required"})"};
		}
		//обработка исклюения парсинга
		catch (const nlohmann::json::exception&)
		{
			return {"HTTP/1.1 400 Bad Request\r\n",
					R"({"error":"invalid json"})"};
		}

		//проверка занято ли имя/ник
		if (nicknames_.count(nickname))
			return {"HTTP/1.1 409 Conflict\r\n",
					R"({"error":"nickname already in use"})"};

		//формирование и добавление пары "номер сесии-имя"
		std::string session_id = "s" + std::to_string(session_id_counter_++);
		sessions_[session_id]  = nickname;
		nicknames_.insert(nickname);

		//сохранение пары в объект json для ответа
		nlohmann::json j;
		j["session_id"] = session_id;
		j["nickname"]	= nickname;
		return {"HTTP/1.1 201 Created\r\n", j.dump()};
	}

	// при запросе POST /api/messages определяем кто шлёт сообщения и разрешено
	// ли ему это
	if (method == "POST" && target == "/api/messages")
	{
		std::string session_id, text;
		try
		{
			auto jsn = nlohmann::json::parse(body);

			//если отсутствует номер сессии или он не является строкой
			if (!jsn.contains("session_id") || !jsn["session_id"].is_string())
				return {"HTTP/1.1 401 Unauthorized\r\n",
						R"({"error":"session_id required"})"};

			//если отсутствует поле text или его значение не строка
			if (!jsn.contains("text") || !jsn["text"].is_string())
				return {"HTTP/1.1 400 Bad Request\r\n",
						R"({"error":"text required"})"};

			session_id = jsn["session_id"].get<std::string>();
			text	   = jsn["text"].get<std::string>();
		}
		catch (const nlohmann::json::exception&)
		{
			return {"HTTP/1.1 400 Bad Request\r\n",
					R"({"error":"invalid json"})"};
		}

		//проверка был ли выдан номер сессии при логине
		auto it = sessions_.find(session_id);
		//если клиент не логинился ранее
		if (it == sessions_.end())
			return {"HTTP/1.1 401 Unauthorized\r\n",
					R"({"error":"invalid session"})"};

		//сохранить сообщение клиента в очередь
		uint64_t id = message_id_counter_++;
		messages_.push_back(StoredMessage{id, it->second, text});

		//ограничить очередь до 1000 сообщений
		while (messages_.size() > 1000u)
			messages_.pop_front();

		return {"HTTP/1.1 201 Created\r\n", R"({"status":"ok"})"};
	}

	//при запросе списка сообщений из истории; GET /api/messages?since_id=
	if (method == "GET" && path == "/api/messages")
	{
		uint64_t since_id = 0;

		//если есть список параметров
		if (!query.empty())
		{
			// ищем параметр since_id в query
			std::string key = "since_id=";

			auto pos = query.find(key);
			if (pos != std::string::npos)
			{
				auto start = pos + key.size();
				auto end   = query.find('&', start);

				std::string val = (end == std::string::npos)
								  ? query.substr(start)
								  : query.substr(start, end - start);
				try
				{
					since_id = static_cast<uint64_t>(std::stoull(val));
				}
				catch (...)
				{
					return {"HTTP/1.1 400 Bad Request\r\n",
							R"({"error":"invalid since_id"})"};
				}
			}
		}

		//собрать все сообщения с id > since_id
		nlohmann::json arr = nlohmann::json::array();

		//для каждой структуры сообщения
		for (const auto& msg : messages_)
		{
			if (msg.id <= since_id)
				continue;

			//создать объект json и добавить в массив
			nlohmann::json j;
			j["id"]		  = msg.id;
			j["nickname"] = msg.nickname;
			j["text"]	  = msg.text;
			arr.push_back(std::move(j));
		}

		nlohmann::json resp;
		//записать json‑массив в качестве значения поля messages
		resp["messages"] = std::move(arr);

		return {"HTTP/1.1 200 OK\r\n", resp.dump()};
	}

	return {"HTTP/1.1 404 Not Found\r\n", R"({"error":"not found"})"};
}

void AsioNetEngine::startWebSocketSession(int fd)
{
	//поиск соединения по дескриптору
	auto it = ws_clients_.find(fd);

	if (it == ws_clients_.end())
		return;

	auto ws = it->second;

	// буфер Beast для одного сообщения WebSocket
	auto buffer = std::make_shared<beast::flat_buffer>();

	ws->async_read(
	  *buffer,
	  [this, fd, ws, buffer](beast::error_code ec,
							 std::size_t	   bytes_transferred) {
		  if (ec)
		  {
			  ServerLogger::getInstance().logErrno(
				"websocket async_read: " + ec.message() + "\n");

			  int fd = ws->next_layer().lowest_layer().native_handle();

			  //убрать соединение из ws_clients_
			  ws_clients_.erase(fd);

			  on_disconnect_(fd);
			  closeClient(fd);
			  return;
		  }

		  //извлечь данные из буфера и сконструировать из него
		  //строку
		  std::string payload{static_cast<const char*>(buffer->data().data()),
							  bytes_transferred};
		  try
		  {
			  //парсинг тела запроса
			  auto jsn = nlohmann::json::parse(payload);

			  //поиск ника в хранилище
			  auto nickname_iter = ws_nicknames_.find(ws);

			  bool has_nickname = nickname_iter != ws_nicknames_.end();

			  //если ника ещё нет, ожидает поле nickname в запросе
			  if (!has_nickname)
			  {
				  if (!jsn.contains("nickname") || !jsn["nickname"].is_string())
				  {
					  auto err = R"({"error":"nickname required"})";

					  sendToClient(fd, err);
					  scheduleNextWebSocketRead(fd);
					  return;
				  }

				  //если поле с ником есть в запросе
				  std::string nickname = jsn["nickname"].get<std::string>();

				  //при пустом нике отправить ошибку и продолжить слушать
				  if (nickname.empty())
				  {
					  auto err = R"({"error":"nickname empty"})";

					  sendToClient(fd, err);
					  scheduleNextWebSocketRead(fd);
					  return;
				  }

				  //сохранить пару соединение-ник
				  ws_nicknames_[ws] = nickname;
				  on_line_(fd, nickname);
				  scheduleNextWebSocketRead(fd);
				  return;
			  }

			  //ник ранее был задан, ожидание поля с сообщением
			  if (!jsn.contains("text") || !jsn["text"].is_string())
			  {
				  auto err = R"({"error":"text required"})";

				  sendToClient(fd, err);
				  scheduleNextWebSocketRead(fd);
				  return;
			  }

			  //сохранить текст сообщения и ник клиента
			  std::string text	   = jsn["text"].get<std::string>();
			  std::string nickname = nickname_iter->second;
			  on_line_(fd, text);

			  //сообщения, переданные через WebSocket сохранить в ту же очередь
			  uint64_t id = message_id_counter_++;
			  messages_.push_back(StoredMessage{id, nickname, text});

			  while (messages_.size() > 1000u)
				  messages_.pop_front();

			  scheduleNextWebSocketRead(fd);
		  }

		  catch (const nlohmann::json::exception&)
		  {
			  // сообщить, что тело - не валидный JSON
			  auto err = R"({"error":"invalid json"})";

			  sendToClient(fd, err);
			  scheduleNextWebSocketRead(fd);
		  }
	  });
}

void AsioNetEngine::handleFirstRequest(const std::shared_ptr<SslSocket>& socket)
{
	//буфер, автоматически меняющий размер при чтении данных из сокета, так
	//как неизвестно заранее сколько байт придёт; данные лежат в памяти
	//одним непрерывным куском
	auto buffer = std::make_shared<beast::flat_buffer>();

	//инструмент для пошаговой сборки HTTP-запроса(http::request_parser),
	//который сохранит результат в строку(http::string_body)
	auto parser = std::make_shared<http::request_parser<http::string_body>>();

	// ограничение на размер тела, чтобы сервер не "уложили" огромным
	// запросом
	parser->body_limit(1024 * 1024);

	//асинхронное чтение по запросам; отличается от boost::asio::async_read,
	//который читает сырые байты, ничего не знает о HTTP и требует проверок
	//и собственной настройки парсинга
	http::async_read(
	  *socket,
	  *buffer,
	  *parser,
	  [this, socket, buffer, parser](beast::error_code ec, std::size_t) {
		  int fd = socket->lowest_layer().native_handle();

		  if (ec)
		  {
			  ServerLogger::getInstance().logErrno(
				"http::async_read: " + ec.message() + "\n");
			  on_disconnect_(fd);
			  closeClient(fd);
			  return;
		  }

		  //если ошибки нет, получить объект запроса в виде строки
		  http::request<http::string_body> req = parser->get();

		  //если в запросе есть заголовок Upgrade: websocket
		  if (ws::is_upgrade(req))
		  {
			  client_sockets_.erase(fd);
			  clients_buffers_.erase(fd);

			  //создание объекта WebSocket поверх ssl сокета
			  auto ws = std::make_shared<WsStream>(std::move(*socket));

			  //  добавляем в список активных WS-клиентов
			  ws_clients_[fd] = ws;

			  /*! установка таймаутов по рекомендациям Beast для сервера
			   *  Handshake Timeout - если WebSocket-"рукопожатие" не
			   произошло спустя 30 сек после(не пришёл HTTP-Upgrade),
			   соединение закрывается
			   * Idle Timeout - если данных нет более 5 минут, соединение
			   закрывается
			   * Automatic PING/PONG - сервер периодически пингует клиента,
			   проверяя жив ли он */

			  ws->set_option(
				ws::stream_base::timeout::suggested(beast::role_type::server));

			  // выполняем WebSocket-"рукопожатие" на основе уже полученного
			  // HTTP-запроса
			  ws->async_accept(req, [this, ws](beast::error_code ec_ws) {
				  if (ec_ws)
				  {
					  ServerLogger::getInstance().logErrno(
						"websocket async_accept: " + ec_ws.message() + "\n");
					  int fd = ws->next_layer().lowest_layer().native_handle();
					  on_disconnect_(fd);
					  ws_clients_.erase(fd);
					  return;
				  }
				  int fd = ws->next_layer().lowest_layer().native_handle();
				  on_new_connection_(fd);

				  // запуск обработки WS-сессии
				  startWebSocketSession(fd);
			  });
			  return;
		  }

		  //для обычного HTTP: REST без WebSocket

		  //выделение компонент из запроса
		  std::string method = req.method_string().to_string();
		  std::string target = req.target().to_string();
		  std::string body	 = req.body();

		  //формирование ответа
		  auto [status_line, response_body] =
			buildHttpResponse(method, target, body);

		  //вычисление длины тела и формирование заголовков ответа
		  std::size_t		 resp_len = response_body.size();
		  auto				 response = std::make_shared<std::string>();
		  std::ostringstream resp;
		  resp << status_line << "Content-Type: application/json\r\n"
			   << "Content-Length: " << resp_len << "\r\n"
			   << "Connection: close\r\n"
			   << "\r\n"
			   << response_body;
		  *response = resp.str();

		  //асинхронная запись ответа и закрытие соединения
		  boost::asio::async_write(
			*socket,
			boost::asio::buffer(*response),
			[this, socket, response](const boost::system::error_code& write_ec,
									 std::size_t) {
				boost::system::error_code ignore_ec;
				socket->lowest_layer().shutdown(tcp::socket::shutdown_both,
												ignore_ec);
				int fd = socket->lowest_layer().native_handle();
				socket->lowest_layer().close(ignore_ec);
				client_sockets_.erase(fd);
				clients_buffers_.erase(fd);
			});
	  });
}

void AsioNetEngine::scheduleNextWebSocketRead(int fd)
{
	if (!ws_write_in_progress_[fd] && write_queues[fd].empty())
		//поставить в очередь для event loop вместо прямого вызова, позволяет
		//завершиться дургому колбэку и не вызвать assertion из их конфликта
		io_context_->post([this, fd]() { startWebSocketSession(fd); });
	else
		ws_pending_read_.insert(fd);
}

void AsioNetEngine::doNextWsWrite(int fd, const std::shared_ptr<WsStream>& ws)
{
	//поиск очереди по дескриптору
	auto it_q = write_queues.find(fd);

	if (it_q == write_queues.end() || it_q->second.empty())
	{
		//выключить флаг записи
		ws_write_in_progress_[fd] = false;
		//проверка ожидается ли чтение
		if (ws_pending_read_.erase(fd) > 0)
			//поставить в очередь для event loop
			io_context_->post([this, fd]() { startWebSocketSession(fd); });
		return;
	}
	//запуск записи для следующей пачки данных
	auto msg = std::make_shared<std::string>(it_q->second.front());
	ws->text(true);
	ws->async_write(boost::asio::buffer(*msg),
					[this, fd, ws, msg](beast::error_code ec, std::size_t) {
						//поиск очереди и удаление только что отправленных
						//данных
						auto it = write_queues.find(fd);
						if (it != write_queues.end() && !it->second.empty())
							it->second.pop();

						if (ec)
						{
							ServerLogger::getInstance().logErrno(
							  "websocket async_write: " + ec.message() + "\n");
							int real_fd =
							  ws->next_layer().lowest_layer().native_handle();
							on_disconnect_(real_fd);
							closeClient(real_fd);
							ws_write_in_progress_[fd] = false;
							return;
						}
						doNextWsWrite(fd, ws);
					});
}

void AsioNetEngine::startReceivingFds(int ipc_fd)
{
	//фиктивный таймер, который никогда не истечёт
	auto timer = std::make_shared<boost::asio::steady_timer>(*io_context_);
	timer->expires_at(boost::asio::steady_timer::time_point::max());
	// никогда не вызовется
	timer->async_wait([timer](boost::system::error_code) {});

	//поток для чтения дескрипторов
	std::thread reader(

	  [this, ipc_fd]() {
		  char buf[64];
		  //переменная, в которую сохраним считанный дескриптор клиента
		  int  fd = -1;
		  for (;;)
		  {
			  auto resSize = readFd(ipc_fd, buf, sizeof(buf), &fd);
			  //при ошибке чтения или некоректном fd завершаем цикл
			  if (resSize < 0)
			  {
				  ServerLogger::getInstance().log("readFd error");
				  break;
			  }

			  if (fd < 0)
			  {
				  // сообщение получено, но fd не передан — пропустить и
				  // попробовать следующее
				  ServerLogger::getInstance().log(
					"readFd:fd не передан в сообщении");
				  continue;
			  }

			  ServerLogger::getInstance().log("Воркер получил fd="
											  + std::to_string(fd));

			  int fd_to_pass = fd;
			  //ставим обработку полученного дескриптора в очередь
			  io_context_->post(
				[this, fd_to_pass]() { onClientFdReceived(fd_to_pass); });
		  }
		  //при выходе остановить io_context
		  io_context_->stop();
	  });
	//отстоединяем поток
	reader.detach();

	//запуск event loop
	io_context_->run();
}

void AsioNetEngine::onClientFdReceived(int fd)
{
	ServerLogger::getInstance().log("onClientFdReceived fd="
									+ std::to_string(fd));
	boost::system::error_code ec;

	tcp::socket socket(*io_context_);

	//отдаём сокету во владение полученный дескриптор
	socket.assign(tcp::v4(), fd, ec);

	if (ec)
	{
		ServerLogger::getInstance().logErrno("assign(fd): " + ec.message());
		::close(fd);
		return;
	}

	auto ssl_socket = std::make_shared<SslSocket>(std::move(socket), *ssl_ctx_);

	ssl_socket->async_handshake(
	  ssl::stream_base::server,
	  [this, ssl_socket](const boost::system::error_code& ec_hs) {
		  if (ec_hs)
		  {
			  ServerLogger::getInstance().logErrno("handshake: "
												   + ec_hs.message());
			  return;
		  }
		  int fd = ssl_socket->lowest_layer().native_handle();
		  client_sockets_.insert(std::make_pair(fd, ssl_socket));
		  clients_buffers_[fd];
		  handleFirstRequest(ssl_socket);
	  });
}
