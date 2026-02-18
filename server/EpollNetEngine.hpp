#pragma once

/*!
 * @file EpollNetEngine.hpp
 * @brief Серверный двидок на epoll
 *
 * @section includes Подключаемые заголовки
 * - <csignal> - средства для обработки сигналов, передаваемых ОС(SIGINT,
 * SIGSEGV, SIGABRT и т.д.)
 * - <cstring>     — для текста ошибки (std::strerror)
 * - <fcntl.h>     - для управления открытым дескриптором
 * - <functional>
 * - <netinet/in.h> — для работы со структурой адреса сокета
 * - <sys/epoll.h>  - для работы с epoll
 * - <unistd.h>     — для использования системных вызовов (close и др.)
 */

#include "INetEngine.hpp"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <iostream>
#include <map>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <vector>

/*!
 * @brief EpollNetEngine — класс, представляющий конкретную реализацию
 * сетевого движка на базе epoll (Linux).
 */
class EpollNetEngine : public INetEngine
{
public:

	//установка алиасов(кратких псевдонимов типов) для задания форматов колбэков
	/*!
	 * onNewConnecion - псевдоним для колбэка подключения нового клиента; тип
	 * - функция с аргументом дескриптора и  без возвращаемого значения
	 */
	using onNewConnetion = std::function<void(int fd)>;

	/*!
	 * onLine - псевдоним для колбэка приёма данных клиента; тип
	 * - функция с аргументом дескриптора и строки сообщения, без возвращаемого
	 * значения
	 */
	using onLine = std::function<void(int fd, const std::string& line)>;

	/*!
	 * onNewConnecion - псевдоним для колбэка отключения нового клиента; тип
	 * - функция с аргументом дескриптора и  без возвращаемого значения
	 */
	using onDisconnect = std::function<void(int fd)>;

	/*!
	 * @brief EpollNetEngine - конструктор, принимающий три псевдонима-типа в
	 * параметрах, по ним создаются три колбэка, которые движок потом вызывает
	 * @param on_new_connection - колбэк подключения
	 * @param on_line - колбэк приёма данных
	 * @param on_disconnect - колбэк отключения
	 */
	EpollNetEngine(onNewConnetion on_new_connection,
				   onLine		  on_line,
				   onDisconnect	  on_disconnect);

	/*!
	 * @brief ~EpollNetEngine - виртуальный деструктор; объект может быть удалён
	 * через указатель на базовый класс
	 */
	virtual ~EpollNetEngine();

	/*!
	 * @note запрет конструктора копирования и оператора призваивания для
	 * дальгейшей работы с сокетами и дескрипторами
	 */
	EpollNetEngine(const EpollNetEngine&)	   = delete;
	EpollNetEngine& operator=(EpollNetEngine&) = delete;

	/*!
	 * @brief startServer - переопределенный метод старта сервера для epoll
	 */
	void startServer(uint16_t port) override;

	/*!
	 * @brief run - переопределенный метод старта сервера для работы
	 * сервера с клиентами на epoll
	 */
	void run() override;

	/*!
	 * @brief stopServer - переопределенный метод остановки сервера на epoll
	 */
	void stopServer() override;

	/*!
	 * @brief sendToClient - отправить клиенту данные
	 * @param fd - дескриптор клиента
	 * @param data - данные
	 * @return true при успешной отправке, иначе false
	 */
	bool sendToClient(int fd, const std::string& data) override;

	/*!
	 * @brief getServerFd - получить дескриптор сервера
	 * @return дескриптор
	 */
	int getServerFd() const override
	{
		return server_fd;
	}

private:

	/*!
	 * @brief setNonBlocking - установить сокет в неблокирующий режим
	 * @param fd - дескриптор
	 * @return 0 режим утсановлен, -1 - ошибка
	 */
	int setNonBlocking(int fd);

	/*!
	 * @brief addToEpoll - добавить дескриптор в цикл событий epoll
	 * @param fd - дескриптор
	 */
	void addToEpoll(int fd);

	/*!
	 * @brief closeClient - закрытие соединения с клиентом
	 * @param fd - дескриптор клиента
	 */
	void closeClient(int fd) override;

	/*!
	 * @param переменные для хранения типов колбэков
	 */
	onNewConnetion on_new_connection_;
	onLine		   on_line_;
	onDisconnect   on_disconnect_;

	/*! @param events_ - массив структур, описывающих события*/
	std::vector<epoll_event> events_;

	/*! @param server_fd - переменная для хранения дескриптора сервера
	 * изначально инициализируются отрицательным значением*/
	int server_fd;
	int epoll_fd_ = -1;

	/*!
	 * @param client_buffers_ - соответствие дескриптора клиента и его
	 * строки-буфера
	 */
	std::map<int, std::string> client_buffers_;

	/*!
	 * @param stop_requested_ - флаг остановки движка; устанавливается true
	 * вызывом stopSever()
	 */
	bool stop_requested_;
};
