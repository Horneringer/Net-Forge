#include "EpollNetEngine.hpp"

#include "ServerLogger.hpp"

using namespace std;

namespace
{
// ServerLogger& logger = ServerLogger::getInstance();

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

} // namespace

EpollNetEngine::EpollNetEngine(onNewConnetion on_new_connection,
							   onLine		  on_line,
							   onDisconnect	  on_disconnect)
	: on_new_connection_(std::move(on_new_connection)),
	  on_line_(std::move(on_line)),
	  on_disconnect_(std::move(on_disconnect)),

	  server_fd(-1),
	  stop_requested_(false)
{}

EpollNetEngine::~EpollNetEngine() {}

void EpollNetEngine::startServer(uint16_t port)
{
	// Создание дескриптора сокета.
	// Параметры: семейство адресов (IPv4), тип сокета потоковый (TCP),
	// протокол для пары семейство+тип. Возвращает целое число или -1 при
	// ошибке.

	server_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

	//если значение дескриптора отрицательное
	if (server_fd < 0)
	{
		//код и содержание ошибки
		ServerLogger::getInstance().logErrno("socket");
		return;
	}

	// Опция включения; для выключения передаётся 0
	int opt = 1;

	// Установка опции сокета: SOL_SOCKET — уровень сокета, SO_REUSEADDR —
	// переиспользование адреса, значение по адресу &opt, размер sizeof(opt).

	//при ошибке
	if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
	{
		ServerLogger::getInstance().logErrno("setsockopt");
		//закрываем сокет
		close(server_fd);
		//сбрасываем дескриптор в изначальное состояние
		server_fd = -1;

		return;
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

	// дескриптор сокета указатель на структуру с адресом; тип структуры
	// sockaddr_in требуется привести к общему sockaddr размер структуры адреса
	// в байтах

	//если привязка не удалась, закрываем соединение
	if (bind(server_fd,
			 reinterpret_cast<sockaddr*>(&server_addr),
			 sizeof(sockaddr))
		< 0)
	{
		ServerLogger::getInstance().logErrno("bind");
		close(server_fd);
		server_fd = -1;

		return;
	}

	//перевод сокета в режим прослушивания
	//дескриптор сокета длина очереди ожидающих подключений
	//если ошибка перевода, то закрываем соединение
	if (listen(server_fd, 1) < 0)
	{
		ServerLogger::getInstance().logErrno("listen");
		close(server_fd);
		server_fd = -1;
		return;
	}

	ServerLogger::getInstance().logErrno("Сервер запущен и слушает");

	return;
}

void EpollNetEngine::run()
{
	if (server_fd < 0)
	{
		ServerLogger::getInstance().logErrno("Сервер не запущен");
		return;
	}

	//регистрируем сигналы и завязываем их на конкретный обработчик
	std::signal(SIGINT, sigIntHandler);
	//перехват сигнала завершения от QtCreator
	std::signal(SIGTERM, sigIntHandler);

	//перевод сокета в неблокирующий режим
	if (setNonBlocking(server_fd) < 0)
	{
		ServerLogger::getInstance().logErrno("setNonBlocking");
		close(server_fd);
		server_fd = -1;
		return;
	}

	//обращение к ядру для создания объекта epoll, возвращает его дескриптор
	epoll_fd_ = epoll_create1(0);

	if (epoll_fd_ < 0)
	{
		ServerLogger::getInstance().logErrno("epoll_create1");
		return;
	}

	addToEpoll(server_fd);

	//размер массива событий
	const int MAX_EVENTS = 64;

	//задаем размер массива под покличество событий
	events_.resize(MAX_EVENTS);

	//цикл работает не пришёл сигнал остановки и не вызвали stopServer
	while (running && !stop_requested_)
	{
		/*!
		 * epoll_wait - ожидание событий на зарегистрированных сокетах
		 * - epoll_fd_ - дескриптор epoll
		 * - events_.data() - указатель на массив событий(с помощью data())
		 * - MAX_EVENTS - максимальный размер массива
		 * таймаут 500 мс
		 * - target_events - количество событий, которые нужно обработать в этой
		 * итерации
		 */
		int target_events =
		  epoll_wait(epoll_fd_, events_.data(), MAX_EVENTS, 500);

		if (target_events < 0)
		{
			if (errno == EINTR)
				ServerLogger::getInstance().logErrno(
				  "Получен сигнал остановки");
			else
				ServerLogger::getInstance().logErrno("epoll_wait");
			break;
		}

		//проход по массиву событий
		for (int i = 0; i < target_events; i++)
		{
			//сохраняем дескриптор очередного события
			int fd = events_[i].data.fd;

			//если событие произошло на серверном дескрипторе
			if (fd == server_fd)
			{
				//приём новых клиентов
				while (true)
				{
					// структура для хранения адреса сокета клиента
					sockaddr_in client_addr{};

					//размер буфера для адреса
					socklen_t client_addr_len = sizeof(client_addr);

					// accept ожидает входящее соединение, возвращает новый
					// дескриптор клиента, либо -1 при ошибке
					int client_fd =
					  accept(server_fd,
							 reinterpret_cast<sockaddr*>(&client_addr),
							 &client_addr_len);

					// если нет ожидающих подключений — выходим из
					// внутреннего цикла
					if (client_fd < 0)
					{
						// если нет ожидающих подключений — выходим из
						// внутреннего цикла
						if (errno == EAGAIN || errno == EWOULDBLOCK)
							break;

						//иначе ошибка
						ServerLogger::getInstance().logErrno("accept");
						break;
					}

					//перевод дескриптора клиента в неблокирующий режим
					if (setNonBlocking(client_fd) < 0)
					{
						ServerLogger::getInstance().logErrno("setNonBlocking");
						close(client_fd);
						continue;
					}

					addToEpoll(client_fd);
					//обнуляем строку сообщения для этого дескриптора
					client_buffers_[client_fd] = "";
					//вызов колбэка обработки нового подключения
					on_new_connection_(client_fd);
				}
				continue;
			}
			//если событие произошло на клиентском дескрипторе
			int	 client_fd = fd;
			//буфер для чтения данных
			char buffer[1024];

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

			recv_size = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
			//при оишбке(-1) или отсутствии данных(0) закрываем соединение
			if (recv_size <= 0)
			{
				closeClient(client_fd);
				//вызов колбэка отключения
				on_disconnect_(client_fd);
				continue;
			}

			//добавление символа конца строки в буфер
			buffer[recv_size] = '\0';
			//дописываем данные в буфер
			client_buffers_[client_fd] += buffer;

			//запись содержимого буфера данного клиента в строку
			std::string& line = client_buffers_[client_fd];

			std::size_t pos;

			//поиск завершенных строк для разбиения на сообщения
			while ((pos = line.find('\n')) != std::string::npos)
			{
				std::string message = line.substr(0, pos);
				line.erase(0, pos + 1);

				//если в сообщении не пусто
				if (!message.empty())
					//вызов колбэка обработки сообщения
					on_line_(client_fd, message);
			}
		}
	}
	//сброс флага, на случай повторного вызова run(если сервер был остановлен)
	stop_requested_ = false;
	if (epoll_fd_ >= 0)
	{
		//закрытие дескриптора epoll и сброс в дефолтное значение
		close(epoll_fd_);
		epoll_fd_ = -1;
		//закрытие дескрипторов клиентов
		for (auto pair : client_buffers_)
			close(pair.first);
	}
	//чистим список буферов
	client_buffers_.clear();

	//закрытие и сброс дескриптора сервера
	if (server_fd >= 0)
	{
		close(server_fd);
		server_fd = -1;
	}
	ServerLogger::getInstance().logErrno("Сервер завершил работу");
}

void EpollNetEngine::stopServer()
{
	stop_requested_ = true;
}

bool EpollNetEngine::sendToClient(int fd, const std::string& data)
{
	//при отправке проверяем что ушли все байты
	int sndB = send(fd, data.c_str(), data.size(), 0);
	return sndB >= 0 && static_cast<size_t>(sndB) == data.size();
}

int EpollNetEngine::setNonBlocking(int fd)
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

void EpollNetEngine::addToEpoll(int fd)
{
	//структура события
	struct epoll_event event;

	//битовая маска событий, которые нам интересны; в данном случае "есть
	//данные для чтения"
	event.events = EPOLLIN;

	//данные, которые вернуться от ядра при наступлении события; в данном
	//случае серверный сокет
	event.data.fd = fd;

	//регистрация серверного дескриптора в epoll
	/*!
	 * - epoll_fd_ - дескриптор объекта epoll
	 * - EPOLL_CTL_ADD - режим добавления в список
	 * - fd - добавляемый дескриптор
	 * - event - указатель на структуру события (какие слушать и что вернуть в
	 * data при наступлении)
	 */
	if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, fd, &event) < 0)
		ServerLogger::getInstance().logErrno("epoll_ctl");
}

void EpollNetEngine::closeClient(int fd)
{
	//удаление дескриптора из списка регистрации epoll
	epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, nullptr);
	//закрытие соединения
	close(fd);
	//удалене буфера клиента из карты
	client_buffers_.erase(fd);
}
