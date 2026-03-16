#pragma once

/*!
 * @file chatServer.hpp
 * @brief Контекстный класс для переключения серверного движка
 *
 * @section includes Подключаемые заголовки
 * - <algorithm> - набор алгоритмов для работы с контейнерами
 * - <memory> - для управления динамической памятью
 * - <stdint.h>    — целочисленные типы фиксированной ширины (std::uint16_t и
 * т.д.)
 */
#include <algorithm>
#include <iostream>
#include <memory>
#include <stdint.h>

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

class INetEngine;

/*!
 @brief chatServer — класс контекста сервера. Реализует протокол чата (приём
 ника, рассылка «ник: текст», уведомления о подключении/отключении), ведёт
 список клиентов и делегирует сетевой I/O выбранному движку (INetEngine).
 */
class chatServer

{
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

	/*!
	 * @brief runWorker - запуск асинхронной обработки соединений из
	 * воркер-процесса
	 * @param fd - дескриптор Unix-сокета
	 * @return true - успех, false - неудача
	 */
	bool runWorker(int ips_fd);

	/*!
	 * @brief stopServer - остановка сервера
	 */
	void stopServer();

	/*!
	 * @brief getServerFd - получить дескриптор серверного сокета
	 * @return дескриптор
	 */
	int getServerFd();

	/*!
	 * @brief setEngine установить реализацию сетевого движка
	 * @param engine - указатель на движок; владение передается данному
	 * классу контекста
	 */
	void setEngine(std::unique_ptr<INetEngine> concrete_engine);

	/*!
	 * @brief handleNewConnection - обработчик нового подключения клиента
	 * (колбэк от движка).
	 * @param fd - дескриптор сокета нового клиента.
	 *
	 * движок вызывает его при accept(); производит добавление клиента в список
	 * и логирование.
	 */
	void handleNewConnection(int fd);

	/*!
	 * @brief handleOnLine - обработчик, который движок вызывает, когда от
	 * клиента пришла готовая строка
	 * @param fd - дескрпитор клиента
	 * @param line - строка с данными
	 */
	void handleOnLine(int fd, const std::string& message);

	/*!
	 * @brief handleDisconnection — колбэк: клиент отключился (движок сообщил о
	 * закрытии сокета).
	 * @param fd Дескриптор сокета отключившегося клиента.
	 */
	void handleDisconnection(int fd);

private:

	/*! @param clients - список клиентов*/
	std::vector<ClientInfo> clients;

	/*! @param engine_ - умный указатель на конкретный движок (конкретная
	 * реализация INetEngine)*/
	std::unique_ptr<INetEngine> engine_;
};
