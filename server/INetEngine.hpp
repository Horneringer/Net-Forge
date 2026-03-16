#pragma once

#include <cassert>
#include <iostream>
#include <stdint.h>

/*!
 * @brief INetEngine - абстрактный класс, представляющий общий интерфейс работы
 * сервера
 */
class INetEngine
{
public:

	/*!
	 * @brief INetEngine - виртуальный деструктор для корретного удаления
	 * объектов-потомков
	 */
	virtual ~INetEngine() = default;

	/*!
	 * @brief startServer - чисто виртуальный метод старта сервера
	 */
	virtual void startServer(uint16_t) = 0;

	/*!
	 * @brief run - чисто виртуальный метод работы сервера с клиентами
	 */
	virtual void run() = 0;

	/*!
	 * @brief runWorker - виртуальный метод асинхронной обработки
	 * соединений из воркер-процесса
	 * @param ips_fd - дескриптор Unix-сокета
	 */
	virtual void runWorker(int ips_fd)
	{
		//выкинуть предупреждение, если метод будет вызван где-то кроме класса
		// Asio-движка
		assert(false && "Method runWorker() must be implemented if called!");
	}

	/*!
	 * @brief stopServer - чисто виртуальный метод остановки сервера
	 */
	virtual void stopServer() = 0;

	/*!
	 * @brief getServerFd - чисто виртуальный метод получения дескриптора
	 * @return дескриптор
	 */
	virtual int getServerFd() const = 0;

	/*!
	 * @brief closeClient - чисто виртуальный метод закрытия соединения клиента
	 * @param fd - дескриптор клиента
	 */
	virtual void closeClient(int fd) = 0;

	/*!
	 * @brief sendToClient - чисто виртуальный метод отправки данныъ клиентам
	 * @param fd - дескриптор клиента
	 * @param data - данные
	 * @return true при успешной отправке, иначе false
	 */
	virtual bool sendToClient(int fd, const std::string& data) = 0;
};
