#pragma once

/*!
 * @file LibeventNetEngine.hpp
 * @brief Серверный движок, реализованный с помощью библиотеки libevent
 *
 * @section includes Подключаемые заголовки
 * - <event2/bufferevent.h> - для работы с буферизованным вводом-выводом
 * - <event2/bufferevent_ssl.h> - ввод-вывод с беспечениемм поддержки протоколов
 * SSL/TLS
 * - <event2/event.h> - набор функций для создания и управления циклом обработки
 * событий
 * - <openssl/err.h> - для диагностики и расшифровки ошибок, возникающих внутри
 * функций OpenSSL
 * - <openssl/ssl.h> - для реализации протоколов SSL и TLS
 * - <signal.h> - для работы с сигналами ОС
 */

#include "INetEngine.hpp"

#include <cerrno>
#include <event2/bufferevent.h>
#include <event2/bufferevent_ssl.h>
#include <event2/event.h>
#include <functional>
#include <map>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <signal.h>
#include <unistd.h>

/*!
 * @brief LibeventNetEngine — класс, представляющий реализацию
 * сетевого движка на базе libevent. Поддерживает шифрование TLS:
 * при включённом SSL клиентские соединения оборачиваются в bufferevent_openssl
 * поверх OpenSSL
 */

class LibeventNetEngine : public INetEngine
{
public:

	/*!
	 * @brief read_cb - колбэк, срабатывающий при новом подключении
	 * @param fd - дескриптор клиента
	 * @param flags - флаги события, из-за которых вызван колбэк (например
	 * EV_READ)
	 * @param arg - аргумент, передаваемый в колбэк
	 */
	static void accept_cb(int fd, short flags, void* user_data);

	/*!
	 * @brief read_cb - колбэк, срабатывающий, если пришли новые данные от
	 * клиента
	 * @param bev - буфер
	 * @param user_data - аргумент, передаваемый в колбэк
	 */
	static void read_cb(struct bufferevent* bev, void* user_data);

	/*!
	 * @brief event_cb -колбэк, срабатывающий на подключение/отключение клиента
	 * + ошибки
	 * @param bev - буфер
	 * @param flags - флаги события, из-за которых вызван колбэк
	 * @param user_data
	 */
	static void event_cb(struct bufferevent* bev, short flags, void* user_data);

	/*!
	 * @brief sig_cb - колбэк для обработки системных сигналов
	 * @param sig - номер сигнала
	 * @param flag - флаг по которому сработал
	 * @param user_data - аргумент для колбэка
	 */
	static void sig_cb(evutil_socket_t sig, short flag, void* user_data);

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
	 * onDisconnect - псевдоним для колбэка отключения клиента; тип
	 * - функция с аргументом дескриптора и без возвращаемого значения
	 */
	using onDisconnect = std::function<void(int fd)>;

	LibeventNetEngine(onNewConnetion on_new_connection,
					  onLine		 on_line,
					  onDisconnect	 on_disconnect);
	virtual ~LibeventNetEngine();

	/*!
	 * @brief startServer - метод старта сервера для libevent
	 */
	void startServer(uint16_t port) override;

	/*!
	 * @brief run - метод старта сервера для работы сервера с клиентами на
	 * libevent
	 */
	void run() override;

	/*!
	 * @brief stopServer - метод остановки сервера на libevent
	 */
	void stopServer() override;

	/*!
	 * @brief getServerFd - метод получения дескриптора
	 * @return дескриптор
	 */
	int getServerFd() const override;

	/*!
	 * @brief closeClient - метод закрытия соединения клиента
	 * @param fd - дескриптор клиента
	 */
	void closeClient(int fd) override;

	/*!
	 * @brief sendToClient - метод отправки данныъ клиентам
	 * @param fd - дескриптор клиента
	 * @param data - данные
	 * @return true при успешной отправке, иначе false
	 */
	bool sendToClient(int fd, const std::string& data) override;

private:

	/*! @param переменные для хранения типов колбэков*/
	onNewConnetion on_new_connection_;
	onLine		   on_line_;
	onDisconnect   on_disconnect_;

	/*!
	 * @param base_ - указатель на объект libevent, управляет циклом
	 * событий и зарегистрированными событиями
	 *
	 * внутри сам выбирает лучший механизм (epoll, kqueue, select и т.д)
	 */
	struct event_base* base_ = nullptr;

	/*!
	 * @param ev - указатель на структуру события, отслеживаемого на стороне
	 * сервера
	 */
	struct event* ev;

	/*! @param bufferevents - набор клиентских дескрипторов и связанных с ними
	 * событиями*/
	std::unordered_map<int, struct bufferevent*> bufferevents;

	/*! @param client_bufferevents_ - соответствие буфера клиента и его
	 * сообщения*/
	std::map<struct bufferevent*, std::string> client_bufferevents_;

	/*! @param server_fd_ - дескриптор сервера*/
	int server_fd_;

	/*! @param sig_int,*sig_term - события-сигналы SIGINT/SIGTERM*/
	struct event *sig_int, *sig_term;

	/*!
	 * @param ssl_ctx_ - указатель на контекст с натройками TLS(SSL) сервера:
	 * протоколы(TLS 1.2, 1.3), ключи шифрования
	 */
	SSL_CTX* ssl_ctx_;
};
