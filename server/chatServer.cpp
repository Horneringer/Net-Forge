#include "chatServer.hpp"

#include "ServerLogger.hpp"

/*!
 * @param running - флаг отвечающий за работу/выключение сервера
 * значение меняется атомарно(без прерываний) в обработчике
 */
static volatile sig_atomic_t running = 1;

/*!
 * @brief singIngHandler - обработчик сигнала от ОС, вызываемый ассинхронно
 * @param принимаемый сигнал
 */
void sigIntHandler(int)
{
	running = 0;
}

chatServer::chatServer() {}

chatServer::~chatServer() {}

bool chatServer::startServer(uint16_t port)
{
	ServerLogger& logger = ServerLogger::getInstance();

	// Создание дескриптора сокета.
	// Параметры: семейство адресов (IPv4), тип сокета потоковый (TCP),
	// протокол для пары семейство+тип. Возвращает целое число или -1 при
	// ошибке.

	server_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

	//если значение дескриптора отрицательное
	if (server_fd < 0)
	{
		//код и содержание ошибки
		logger.log(std::string("socket") + std::strerror(errno) + "\n");
		return false;
	}

	// Опция включения; для выключения передаётся 0
	int opt = 1;

	// Установка опции сокета: SOL_SOCKET — уровень сокета, SO_REUSEADDR —
	// переиспользование адреса, значение по адресу &opt, размер sizeof(opt).

	//при ошибке
	if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
	{
		logger.log(std::string("setsockopt") + std::strerror(errno) + "\n");
		//закрываем сокет
		close(server_fd);
		//сбрасываем дескриптор в изначальное состояние
		server_fd = -1;

		return false;
	}

	//заполнение полей структуры адреса

	sockaddr_in server_addr{};
	//семейство адресов, в данном случае IPv4(должно совпадать с семейством
	//сокета)
	server_addr.sin_family		= AF_INET;
	//на каких адресах слушать(в данном случае на всех IP машины)
	server_addr.sin_addr.s_addr = INADDR_ANY;

	//номер порта, накотором слушать(переведён в сетевой порядок байт)
	server_addr.sin_port = htons(port);

	// привязка сокета к адресу и порту

	// дескриптор сокета
	// указатель на структуру с адресом; тип структуры sockaddr_in требуется
	// привести к общему sockaddr
	// размер структуры адреса в байтах

	//если привязка не удалась, закрываем соединение
	if (bind(server_fd,
			 reinterpret_cast<sockaddr*>(&server_addr),
			 sizeof(sockaddr))
		< 0)
	{
		logger.log(std::string("bind") + std::strerror(errno) + "\n");
		close(server_fd);
		server_fd = -1;

		return false;
	}

	//перевод сокета в режим прослушивания

	// дескриптор сокета
	// длина очереди ожидающих подключений

	//если ошибка перевода, то закрываем соединение
	if (listen(server_fd, 1) < 0)
	{
		logger.log(std::string("listen") + std::strerror(errno) + "\n");
		close(server_fd);
		server_fd = -1;
		return false;
	}

	logger.log("Сервер запущен и слушает\n");

	return true;
}

void chatServer::run()
{
	ServerLogger& logger = ServerLogger::getInstance();

	if (server_fd < 0)
	{
		logger.log("Сервер не запущен\n");
		return;
	}

	//регистрируем обработчик и завязываем его на конкретный сигнал
	std::signal(SIGINT, sigIntHandler);

	//перевод сокета в неблокирующий режим
	if (setNonBlock(server_fd) < 0)
	{
		logger.log(std::string("setNonBlock") + std::strerror(errno) + "\n");
		close(server_fd);
		server_fd = -1;
		return;
	}

	//обращение к ядру для создания объекта epoll, возвращает его дескриптор
	int epoll_fd = epoll_create1(0);

	if (epoll_fd < 0)
	{
		logger.log(std::string("epoll_create1") + std::strerror(errno) + "\n");
		return;
	}

	//структура события
	struct epoll_event event;

	//битовая маска событий, которые нам интересны; в данном случае "есть
	//данные для чтения"
	event.events  = EPOLLIN;
	//данные, которые вернуться от ядра при наступлении события; в данном
	//случае серверный сокет
	event.data.fd = server_fd;

	//регистрация серверного дескриптора в epoll

	/*!
	 * - epoll_fd - дескриптор объекта epoll
	 * - EPOLL_CTL_ADD - режим добавления в список
	 * - server_fd - добавляемый дескриптор
	 * - event - указатель на структуру события (какие слушать и что вернуть в
	 * data при наступлении)
	 */
	if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &event) < 0)
	{
		logger.log(std::string("epoll_ctl") + std::strerror(errno) + "\n");
		//при ошибке закрыть дескриптор самого объекта epoll
		close(epoll_fd);
		return;
	}

	//размер массива событий
	const int MAX_EVENTS = 64;

	//массив событий
	struct epoll_event events[MAX_EVENTS];

	//если
	while (running)
	{
		/*!
		 * - target_events - ожидание событий на зарегистрированных сокетах
		 * - epoll_fd - дескриптор epoll
		 * - events - указатель на массив событий
		 * - MAX_EVENTS - максимальный размер массива
		 * таймаут 500 мс
		 * - target_events - количество событий, которые нужно обработать в этой
		 * итерации
		 */
		int target_events = epoll_wait(epoll_fd, events, MAX_EVENTS, 500);

		if (target_events < 0)
		{
			logger.log(std::string("epoll_wait") + std::strerror(errno) + "\n");
			break;
		}

		//проход по массиву событий
		for (int i = 0; i < target_events; i++)
		{
			//досрочное завершение перебора
			if (!running)
				break;

			//сохраняем дескриптор очередного события
			int fd = events[i].data.fd;

			//если событие произошло на серверном дескрипторе
			if (fd == server_fd)
			{
				//приём новых клиентов
				while (true)
				{
					// структура для хранения адреса сокета клиента
					sockaddr_in client_addr;

					//размер буфера для адреса
					socklen_t client_addr_len = sizeof(client_addr);

					ClientInfo client;

					// accept ожидает входящее соединение, возвращает новый
					// дескриптор клиента, либо -1 при ошибке
					client.client_fd =
					  accept(server_fd,
							 reinterpret_cast<sockaddr*>(&client_addr),
							 &client_addr_len);

					if (client.client_fd < 0)
					{
						// если нет ожидающих подключений — выходим из
						// внутреннего цикла
						if (errno == EAGAIN || errno == EWOULDBLOCK)
							break;

						//иначе ошибка
						logger.log(std::string("accept") + std::strerror(errno)
								   + "\n");
						break;
					}

					//перевод в неблокирующий режим клиента
					if (setNonBlock(client.client_fd) < 0)
					{
						logger.log(std::string("setNonBlock")
								   + std::strerror(errno) + "\n");
						close(client.client_fd);
						continue;
					}

					client.line.clear();
					//добавление клиента в список
					clients.push_back(client);

					//сохраняем клиентский дескриптор
					event.data.fd = client.client_fd;
					//выставляем ему тип отслеживаемого события
					event.events  = EPOLLIN;

					//регистрируем дескриптор клента в epoll
					if (epoll_ctl(epoll_fd,
								  EPOLL_CTL_ADD,
								  client.client_fd,
								  &event)
						< 0)
					{
						logger.log(std::string("epoll_ctl ADD client")
								   + std::strerror(errno) + "\n");
						//при ошибке закрываем соединение
						close(client.client_fd);
						//удаляем клиента из списка
						clients.pop_back();
					}
					logger.log(std::string("Клиент подключился ")
							   + std::strerror(errno) + "\n");
				}
			}
			// событие на сокете клиенте
			else
			{
				//ищем нужную структуру клиента по дескриптору
				auto it = std::find_if(clients.begin(),
									   clients.end(),
									   [fd](const ClientInfo& clInf) {
										   return clInf.client_fd == fd;
									   });
				if (it == clients.end())
					continue;

				//обработка новых данных от клиента
				bool result =
				  processingClient(epoll_fd, it->client_fd, it->line);

				if (!result)
				{
					std::string disconnect_notify =
					  it->nickname + " отключился\n";

					sentToAll(clients,
							  epoll_fd,
							  it->client_fd,
							  disconnect_notify);

					//при ошибке закрываем соединение
					close(it->client_fd);
					//удаляем дескриптор из списка регистрации epoll
					epoll_ctl(epoll_fd, EPOLL_CTL_DEL, it->client_fd, nullptr);
					//удаляем структуру клиента из списка
					clients.erase(it);
				}
			}
		}
	}

	logger.log(std::string("Ожидание сервера прекращено ")
			   + std::strerror(errno) + "\n");
	//закрываем epoll
	close(epoll_fd);
	//закрытие соединения сервера
	close(server_fd);
	logger.log(std::string("Закрытие соединения... ") + std::strerror(errno)
			   + "\n");
	//серверный дескриптор в начальное состояние
	server_fd = -1;
	logger.log(std::string("Соединение закрыто ") + std::strerror(errno)
			   + "\n");
}

bool chatServer::processingClient(int		   epoll_fd,
								  int		   client_fd,
								  std::string& line)
{
	ServerLogger& logger = ServerLogger::getInstance();

	ClientInfo* curr_client = nullptr;

	//поиск структуры конкретного клиента по дескриптору
	for (int i = 0; i < clients.size(); i++)
		if (clients.at(i).client_fd == client_fd)
		{
			curr_client = &clients.at(i);
			break;
		}

	//буфер для чтения данных клиента
	char buffer[buffer_size];

	//длина прочитанного сообщения в байтах за один вызов recv
	ssize_t recv_size;

	//цикл чтения данных из сокета

	/*!
	 * - client_fd — дескриптор клиентского сокета;
	 * - buffer — куда читать;
	 * чтение максимум buffer_size - 1 байт, один
	 * - 0 - без особых флагов
	 * байт под завершающий '\0'
	 */
	while ((recv_size = recv(client_fd, buffer, sizeof(buffer) - 1, 0)) > 0)
	{
		//добавление символа конца стоки
		buffer[recv_size] = '\0';

		//добавление содеримого буфера к накопленной строке
		line += buffer;

		std::size_t pos;

		//поиск завершенных строк для разбиения на сообщения
		while ((pos = line.find('\n')) != std::string::npos)
		{
			std::string message = line.substr(0, pos);
			line.erase(0, pos + 1);

			//если в сообщении не пусто
			if (!message.empty())
			{
				//если имя/ник ещё не задан
				if (curr_client && curr_client->nickname.empty())
				{
					//первое сообщение = имя/ник
					curr_client->nickname = message;
					std::string connect_notify =
					  curr_client->nickname + " подключился\n";

					//информируем всех о новом клиенте
					for (int i = 0; i < clients.size(); i++)
					{
						if (send(clients.at(i).client_fd,
								 connect_notify.c_str(),
								 connect_notify.size(),
								 0)
							< 0)
						{
							logger.log(std::string("send")
									   + std::strerror(errno) + "\n");

							epoll_ctl(epoll_fd,
									  EPOLL_CTL_DEL,
									  clients.at(i).client_fd,
									  0);
							close(clients.at(i).client_fd);
							clients.erase(clients.begin() + i);
							i--;
							return false;
						}
					}
					continue;
				}

				//добавляем '\n' чтобы обратно клиент получил строку в
				//переводом строки
				message += '\n';

				//формат сообщения имя: текст
				std::string full_message;

				//если имя/ник задан, формируем сообщение
				if (!curr_client->nickname.empty())
					full_message =
					  curr_client->nickname + ": " + message + "\n";
				//иначе сообщение анонимно
				else
					full_message = message + "\n";

				//рассылка полученного сообщения всем клиентам, кроме
				//отправителя

				/*!
				 * - client_fd — дескриптор сокета, куда отправлять
				 * - message.c_str() — адрес первого байта буфера
				 * - message.size() — сколько байт из этого буфера отправить
				 * - 0 - без особых флагов
				 * возвращает число отправленных байт или -1 при ошибке
				 */

				sentToAll(clients, epoll_fd, client_fd, full_message);
			}
		}
	}

	//если считано 0
	if (recv_size == 0)
		//клиент отключился
		return false;

	//клиент всё ещё подключен, но данных пока нет
	if (recv_size == -1 && errno == EAGAIN)
	{
		return true;
	}
	//другая комбинация будет ошибкой
	else if (recv_size == -1 && errno != EAGAIN)
	{
		logger.log(std::string("recv") + std::strerror(errno) + "\n");
		return false;
	}

	return true;
}

bool chatServer::sentToAll(std::vector<ClientInfo>& clients,
						   int						epoll_fd,
						   int						client_fd,
						   std::string&				message)
{
	ServerLogger& logger = ServerLogger::getInstance();

	//рассылка полученного сообщения всем клиентам, кроме
	//отправителя

	/*!
	 * - client_fd — дескриптор сокета, куда отправлять
	 * - message.c_str() — адрес первого байта буфера
	 * - message.size() — сколько байт из этого буфера отправить
	 * - 0 - без особых флагов
	 * возвращает число отправленных байт или -1 при ошибке
	 */
	for (int i = 0; i < clients.size(); i++)
	{
		if (clients.at(i).client_fd != client_fd)
		{
			if (send(clients.at(i).client_fd,
					 message.c_str(),
					 message.size(),
					 0)
				< 0)
			{
				//при ошибке закрываем соединение
				logger.log(std::string("send") + std::strerror(errno) + "\n");

				//снимаем дескриптор с регистрации в epoll
				epoll_ctl(epoll_fd, EPOLL_CTL_DEL, clients.at(i).client_fd, 0);
				close(clients.at(i).client_fd);
				//удаляем клиента из списка
				clients.erase(clients.begin() + i);
				//сдвигаем индекс после удаления на 1 позицию назад
				i--;
				return false;
			}
		}
	}
	return true;
}

int setNonBlock(int fd)
{
	//сохраняем текущее состояние дескриптора, набор его флагов(битов)
	/*!
	 * - fd - дескриптор
	 * - F_GETFL - опция получения флагов
	 */
	int flags = fcntl(fd, F_GETFL, 0);

	//возврат -1 - ошибка
	if (flags == -1)
		return -1;

	//установка нового состояния путём включения бита неблокирующего режима
	//через побитовое ИЛИ
	if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1)
		return -1;
	return 0;
}
