#pragma once

/*!
 * @file chatserver.hpp
 * @brief Реализация сервера чата (POSIX-сокеты).
 *
 * @section includes Подключаемые заголовки
 * - <netinet/in.h> — для работы со структурой адреса сокета
 * - <stdint.h>    — целочисленные типы фиксированной ширины (std::uint16_t и
 * т.д.)
 * - <unistd.h>    — для использования системных вызовов (close и др.)
 * - <cerrno>      — для использования errno
 * - <cstring>     — для текста ошибки (std::strerror)
 * - <fcntl.h>     - для управления открытым дескриптором
 * - <sys/epoll.h> - для работы с epoll
 * - <cerrno> - средства для обработки сигналов, передаваемых ОС(SIGINT,
 * SIGSEGV, SIGABRT и т.д.)
 */

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <netinet/in.h>
#include <stdint.h>
#include <sys/epoll.h>
#include <unistd.h>
#include <vector>

/*!
 * @brief ClientInfo - структура клиента
 * @param client_fd - дескриптор
 * @param line - накапливаемая строка сообщений
 * @param nickname - имя/ник клиента
 */
struct ClientInfo
{
	int			client_fd;
	std::string line;
	std::string nickname;
};

/*!
 * @brief setNonBlock - функция перевода сокета в неблокирующий режим
 * @param server_fd - дескриптор сокета
 * @return дескриптор в неблокирующем режиме
 */
static int setNonBlock(int fd);

/*!
 * @brief The chatServer - класс сервера. Принимает несколько клиентов
 * одновременно за счёт мультиплексирования (epoll). Сокеты в работают в
 * неблокирующем режиме. Рассылает входящие сообщения всем подключённым
 * клиентам.
 */
class chatServer

{
	/*!
	 * @param buffer_size - размер буфера для чтения данных, вычисляемый на
	 * этапе компиляции
	 */
	static constexpr int buffer_size = 1024;

public:

	chatServer();
	~chatServer();

	/*!
	 * @brief startServer - старт сервера
	 * @param port - порт
	 * @return true, если сервер запущен, иначе false
	 */
	bool startServer(uint16_t port);

	/*!
	 * @brief run - основной цикл ожидания клиентов для обработки
	 */
	void run();

private:

	/*!
	 * @brief processingClient - метод обработки клиента по дескриптору
	 * @param client_fd - дескриптор клиента
	 * @param line - накопленная строка
	 * @param epoll_fd - дескриптор объекта epoll
	 * @return true, если клиент подключен, иначе false(recv вернул 0 или
	 * ошибку)
	 */
	bool processingClient(int epoll_fd, int client_fd, std::string& line);

	/*!
	 * @brief sentToAll - метод рассылки сообщения всем клиентам
	 * @param clients - список клиентов
	 * @param epoll_fd - дескриптор объекта epoll
	 * @param client_fd - дескриптор клиента
	 * @param message - строка сообщения
	 * @return true при успешной отправке, иначе false
	 */
	bool sentToAll(std::vector<ClientInfo>& clients,
				   int						epoll_fd,
				   int						client_fd,
				   std::string&				message);

	/*! @param clients - список клиентов*/
	std::vector<ClientInfo> clients;

	/*! @param server_fd - переменная для хранения дескриптора сервера
	 * изначально инициализируются отрицательным значением*/
	int server_fd = -1;

	/*! @param server_addr переменная для хранения структуры адреса(IP + port)
	 * сокета*/
	sockaddr_in server_addr;
};
