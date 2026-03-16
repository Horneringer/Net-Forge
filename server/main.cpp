#include "AsioNetEngine.hpp"
#include "EpollNetEngine.hpp"
#include "LibeventNetEngine.hpp"
#include "LibuvNetEngine.hpp"
#include "ServerLogger.hpp"
#include "chatServer.hpp"

#include <iostream>
#include <sys/types.h>
#include <sys/wait.h>

using namespace std;

namespace
{
ServerLogger& logger = ServerLogger::getInstance();

} // namespace

volatile sig_atomic_t server_stop = 0;

void shutdownHandler(int)
{
	server_stop = 1;
}

/*! отправка по Unix-сокету обычных данных (buf) и/или одного дескриптора(fd).
 *  возвращает число отправленных байт данных или -1 при ошибке.*/
ssize_t sendFd(int ipc_socket, void* buf, ssize_t buflen, int fd)
{
	ssize_t		  size;
	//структура данных, которую отпраялем с помощью sendmsg, описывает всё
	//сообщение целиком
	struct msghdr msg;
	//один «кусок» данных (адрес + длина), нужен для обычного тела сообщения
	struct iovec  iov;

	// объект под служебные данные(control data)
	union
	{
		// указатель на заголовок служебного сообщения
		struct cmsghdr cmsghdr;

		// размер буфера, достаточный для передачи одного int (дескриптора)
		char control[CMSG_SPACE(sizeof(int))];
	} cmsgu;

	struct cmsghdr* cmsg;

	//данные, отправляемые как тело сообщения; buflen не может быть равен 0!
	iov.iov_base = buf;
	iov.iov_len	 = buflen;

	msg.msg_name = NULL, msg.msg_namelen = 0;
	// массив кусков данных (в данном случае один — iov)
	msg.msg_iov	   = &iov;
	msg.msg_iovlen = 1;

	//если передаваемый дескриптор валидный
	if (fd != -1)
	{
		// указываем, что служебные данные лежат в cmsgu.control
		msg.msg_control	   = cmsgu.control;
		msg.msg_controllen = sizeof(cmsgu.control);

		// CMSG_FIRSTHDR(&msg) — указатель на первый блок служебных данных
		cmsg		   = CMSG_FIRSTHDR(&msg);
		cmsg->cmsg_len = CMSG_LEN(sizeof(int));

		// уровень сокетный
		cmsg->cmsg_level = SOL_SOCKET;
		// тип: передача прав на дескриптор (ядро создаст fd у процесса-воркера)
		cmsg->cmsg_type	 = SCM_RIGHTS;

		// CMSG_DATA(cmsg) — указатель на «тело» служебного блока; туда кладём
		// значение fd
		*((int*)CMSG_DATA(cmsg)) = fd;
	}
	// дескриптор не передан — control не используем
	else
	{
		msg.msg_control	   = NULL;
		msg.msg_controllen = 0;
	}

	size = sendmsg(ipc_socket, &msg, 0);
	//	if (size < 0)
	//		logger.log("sendmsg - ошибка отправки дескриптора");
	if (size < 0)
	{
		logger.log("sendmsg error, errno=" + std::to_string(errno));
		return -1;
	}
	return size;
}

/*! Приём по Unix-сокету: читаются байты в buf и один дескриптор
 *  если fd == nullptr, принимаются только байты через read()
 *  возвращает число прочитанных байт или -1 при ошибке.
 */
ssize_t readFd(int ipc_socket, void* buf, ssize_t buflen, int* fd)
{
	ssize_t size;

	//указатель на дескриптор валиден
	if (fd)
	{
		struct msghdr msg;
		struct iovec  iov;

		union
		{
			struct cmsghdr cmsghdr;

			char control[CMSG_SPACE(sizeof(int))];
		} cmsgu;

		struct cmsghdr* cmsg;

		// структура для принятых байтов
		iov.iov_base = buf;
		iov.iov_len	 = buflen;

		msg.msg_name = NULL, msg.msg_namelen = 0;
		msg.msg_iov	   = &iov;
		msg.msg_iovlen = 1;

		// буфер под служебных данных
		msg.msg_control	   = cmsgu.control;
		msg.msg_controllen = sizeof(cmsgu.control);

		//чтение из сокета данных
		size = recvmsg(ipc_socket, &msg, 0);

		if (size < 0)
		{
			logger.log("readFd: recvmsg error");
			return -1;
		}

		// указатель на первый блок служебных данных в принятом сообщении
		cmsg = CMSG_FIRSTHDR(&msg);

		// если управляющих данных нет или блок не того размера — fd не
		// передавался
		if (cmsg == NULL || cmsg->cmsg_len != CMSG_LEN(sizeof(int)))
		{
			*fd = -1;
			return size;
		}

		// проверка уровня
		if (cmsg->cmsg_level != SOL_SOCKET)
		{
			logger.log("Неверный cmsg_level %d\n");
			*fd = -1;
			return size;
		}

		// проверка типа
		if (cmsg->cmsg_type != SCM_RIGHTS)
		{
			logger.log("readFd: неверный cmsg_type");
			*fd = -1;
			return size;
		}
		// достаем занчение дескриптора
		*fd = *((int*)CMSG_DATA(cmsg));
	}

	// принимаем только байты
	else
	{
		size = read(ipc_socket, buf, buflen);
		if (size < 0)
		{
			logger.log("readFd: read error");
			return -1;
		}
	}
	return size;
}

int main(int argc, char* argv[])
{
	/*! @note - форматы запуска сервера
	 * ./server              порт по умолчанию 5000
	 * ./server --port 6000  явно заданный порт
	 * ./server -p 7000      краткая форма
	 */

	//значение порта сервера по умолчанию
	uint16_t port = 5000;

	//значение движка по умолчанию
	std::string backend = "asio"; /*"libevent";*/

	//рабор аргументов командной строки
	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];

		//если встретили --port или -p
		if (arg == "--port" || arg == "-p")
		{
			//если данный аргумент является последним, то значение порта не
			//указано
			if (i + 1 >= argc)
			{
				std::cout << "Флаг " << arg << "требует значение порта"
						  << std::endl;
				return 1;
			}

			/*!
			 * перевод порта из строки в тип long
			 * port_str - указатель на начало строки
			 * endptr - указатель на первый символ после прочитанного числа
			 * основание системы счисления - десятичная
			 *
			 * strtol читает начальное числовое префикс, сохраняя его в value,
			 * endptr в итоге указывает на '\0', либо на первый символ после
			 * префикса, если он есть
			 *
			 * @note при argv[++i] индекс становится равен 2, а на следующей
			 * итерации после ++i i==3 - выход их цикла
			 */
			const char* port_str = argv[++i];
			char*		endptr	 = nullptr;
			long		value	 = std::strtol(port_str, &endptr, 10);

			//если после конца строки что-то кроме "\0" или значение порта не
			//корректно
			if (*endptr != '\0' || value <= 0 || value > 65535)
			{
				std::cout << "Некорректный порт" << port_str << std::endl;
				return 1;
			}

			//кастуем long в uint16_t
			port = static_cast<uint16_t>(value);
		}
		//если встретили --backend или -b
		else if (arg == "--backend" || arg == "-b")
		{
			if (i + 1 >= argc)
			{
				std::cout << "Флаг " << arg
						  << " требует значение серверного движка" << std::endl;
				return 1;
			}

			//сохраняем следующий аргумент
			std::string next = argv[++i];

			//если он пуст или начинается с '-'
			if (next.empty() || next[0] == '-')
			{
				std::cout << "Флаг " << arg
						  << " требует значение серверного движка" << std::endl;
				return 1;
			}
			//переходим к следующему аргументу и сохраняем
			backend = next;
		}
		//если запись некорректна
		else
		{
			std::cerr << "Неизвестный аргумент: " << arg << "\n";
			std::cerr << "Использование: " << argv[0]
					  << "[--backend|-b <движок>]"
					  << " [--port|-p <порт>]\n";
			return 1;
		}
	}

	chatServer chatServer;

	logger.log("Старт сервера...");

	//объявление колбэков
	//лямбда «привязана» к объекту chatServer по ссылке
	//при вызове колбэка движок передаёт нужные аргументы в каждую
	auto onNewConnection = [&chatServer](int fd) {
		chatServer.handleNewConnection(fd);
	};

	auto onLine = [&chatServer](int fd, const std::string& line) {
		chatServer.handleOnLine(fd, line);
	};

	auto onDisconnect = [&chatServer](int fd) {
		chatServer.handleDisconnection(fd);
	};

	//установка конкретной реализации серверного движка
	//конструирование умного указателя на объект и установка колбэков на события

	//устанавливаем движок для сервера в зависимости от аргумента
	if (backend == "epoll")
	{
		chatServer.setEngine(std::make_unique<EpollNetEngine>(onNewConnection,
															  onLine,
															  onDisconnect));
	}
	else if (backend == "libevent")
	{
		chatServer.setEngine(
		  std::make_unique<LibeventNetEngine>(onNewConnection,
											  onLine,
											  onDisconnect));
	}
	else if (backend == "libuv")
	{
		chatServer.setEngine(std::make_unique<LibuvNetEngine>(onNewConnection,
															  onLine,
															  onDisconnect));
	}
	else if (backend == "asio")
	{
		chatServer.setEngine(std::make_unique<AsioNetEngine>(onNewConnection,
															 onLine,
															 onDisconnect));
	}
	else
	{
		std::cerr << "Неизвестный аргумент: ";
		std::cerr << "Использование: " << argv[0] << "[--backend|-b <движок>]"
				  << " [--port|-p <порт>]\n";
		return 1;
	}

	/*! создение UNIX сокета(двустороннего канала) для общения родительских
	 * процессов на одной машине
	 * AF_UNIX - протокол для связи внутри одной ОС
	 * SOCK_DGRAM - тип сокета UDP, сохраняет границы переданных пакетов
	 * протокол выбирается автоматически
	 * fds - массив дескрипторов, куда функция запишет дескрипторы созданных
	 * сокетов; fds[0] - первый конец канал, fds[1] - второй конец канала
	 */

	//при ошибке старта - выход
	if (!chatServer.startServer(port))
		return 1;

	//массив дескрипторов пары сокетов
	int fds[2];

	//получить рекомендованное число потоков выполнения(число логических ядер)
	//не превышающее 12
	//если hardware_concurrency вернет 0, то всеравно будет максимум 1 хотя бы
	//воркер
	const unsigned kern_num =
	  std::max(1u, std::min(std::thread::hardware_concurrency(), 12u));

	std::vector<int> ipc_master_ends(kern_num);
	std::vector<int> ipc_worker_ends(kern_num);

	for (unsigned int i = 0; i < kern_num; i++)
	{
		//создать пару соединенных неименованных сокетов для обеспечения быстрой
		//двусторонней связи между процессами на одной машине(Unix-сокет)
		if (socketpair(AF_UNIX, SOCK_DGRAM, 0, fds) < 0)
		{
			logger.log("socketpair() error");
			return 1;
		}

		//для каждого ядра
		// мастер будет слать в этот конец
		ipc_master_ends[i] = fds[0];
		// конерктный воркер будет читать из этого
		ipc_worker_ends[i] = fds[1];

		int flags = fcntl(ipc_master_ends[i], F_GETFL, 0);
		fcntl(ipc_master_ends[i], F_SETFL, flags | O_NONBLOCK);
	}

	//массив id воркер-процессов
	std::vector<pid_t> child_pids(kern_num);

	//создаем kern_num воркеров, по одному на ядро
	for (unsigned int i = 0; i < kern_num; i++)
	{
		pid_t pid = fork();

		//ошибка fork
		if (pid < 0)
		{
			logger.log("fork(): ошибка создания процесса");
			return 1;
		}

		//дочерний процесс(worker)
		if (pid == 0)
		{
			//для каждого воркера закрыть все дескрипторы кроме своего
			for (unsigned j = 0; j < kern_num; j++)
			{
				close(ipc_master_ends[j]);
				if (j != i)
					close(ipc_worker_ends[j]);
			}
			//запуск асинхронной обработки соединений
			if (!chatServer.runWorker(ipc_worker_ends[i]))
				return 1;
			return 0;
		}
		//родительский процесс(master) pid > 0
		else
		{
			//сохранить id воркера
			child_pids[i] = pid;
			//закрыть конец воркера
			close(ipc_worker_ends[i]);
		}
	}

	// здесь мастер один, все воркеры уже запущены

	//структура с поисанием обработки сигналов
	struct sigaction sa = {};
	//установка обработчика
	sa.sa_handler		= shutdownHandler;
	//набор сигналов, блокирующихся на время выполнения обработчика(в данном
	//случае никакие)
	sigemptyset(&sa.sa_mask);
	//Флаги поведения, 0 - без доп. опций
	sa.sa_flags = 0;

	//регистрация для сигналов нового действия из sa
	//возвращает 0 при успехе, иначе -1
	if (sigaction(SIGTERM, &sa, nullptr) != 0)
		logger.log("sigaction SIGTERM failed");
	if (sigaction(SIGINT, &sa, nullptr) != 0)
		logger.log("sigaction SIGINT failed");

	int server_fd = chatServer.getServerFd();

	unsigned worker_index = 0;

	unsigned accept_count = 0;
	for (;;)
	{
		if (server_stop)
			break;

		int status = 0;
		// забрать всех завершённых детей (зомби), не блокируясь
		if (++accept_count % 100 == 0)

			while (waitpid(-1, &status, WNOHANG) > 0)
				;

		int client_fd = ::accept(server_fd, nullptr, nullptr);
		if (client_fd < 0)
		{
			if (errno == EINTR)
				break;
			logger.log("::accept error");
			continue;
		}

		logger.log("accept ok, fd=" + std::to_string(client_fd));

		char buf[8]	 = {'x'};
		//рассылка дескрипторов всем воркерам
		auto resSize = sendFd(ipc_master_ends[worker_index], buf, 1, client_fd);
		if (resSize < 0)
		{
			if (errno == EAGAIN)
			{
				logger.log("sendFd EAGAIN, буфер IPC полон");
			}
			else
			{
				logger.log("Дескриптор не передан, errno="
						   + std::to_string(errno));
			}
			continue;
		}
		logger.log("sendFd ok, to worker " + std::to_string(worker_index));
		//закрыть клиентский сокет после передачи воркеру
		::close(client_fd);

		//деление с остатком на kern_num позволяет циклически перебирать номера
		//воркеров, то есть за последним 11м снова будет 0й
		worker_index = (worker_index + 1) % kern_num;
	}

	logger.log("Завершение мастера, ожидание воркеров...");
	for (unsigned i = 0; i < kern_num; i++)
	{
		int status = 0;
		/*! ожидание завершения конкретного дочернего процесса
		возвращает: pid дочернего процесса, который завершил выполнение
		* возвращает:
		* 0, если использовался флаг WNOHANG и ни один дочерний процесс пока
		еще недоступен,
		* -1 в случае ошибки (в этом случае переменной errno присваивается
		соответствующее значение).*/
		if (waitpid(child_pids[i], &status, 0) == -1)
			logger.log("waitpid error");
	}
	return 0;
}
