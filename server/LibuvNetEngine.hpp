#pragma once

/*!
 * @file LibeventNetEngine.hpp
 * @brief Серверный движок, реализованный с помощью библиотеки libuv
 *
 * @section includes Подключаемые заголовки
 * - <openssl/err.h> - для диагностики и расшифровки ошибок, возникающих внутри
 * функций OpenSSL
 * - <openssl/ssl.h> - для реализации протоколов SSL и TLS
 * - <uv.h> - для работы с циклом событий libuv и асинхронного ввода-вывода
 */

#include "INetEngine.hpp"
#include "ServerLogger.hpp"

#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <uv.h>

/*!
 * @brief LibuvNetEngine - класс, представляющий реализацию сетевого движка на
 * базе libuv. Поддерживает шифрование SSL/TLS
 */
class LibuvNetEngine : public INetEngine

{
public:

	/*!
	 * @brief connect_cb - колбэк, срабатывающий при новом
	 * подключении(вызывается из uv_listen)
	 * @param server_stream - слушающий поток (серверная ручка uv_tcp_t*,
	 * приведённая к uv_stream_t*)
	 * @param status - код результата 0 при успехе, < 0 при ошибке
	 */
	static void connect_cb(uv_stream_t* server_stream, int status);

	/*!
	 * @brief server_close_cb - колбэк, срабатыващий при остановке
	 * сервера(вызывается из uv_close)
	 * @param handle - указатель на серверную ручку
	 */
	static void server_close_cb(uv_handle_t* handle);

	/*!
	 * @brief client_close_cb - колбэк, срабатыващий при остановке закрытии
	 * соединения с клиентом
	 * @param handle - указатель на клиентскую ручку
	 */
	static void client_close_cb(uv_handle_t* handle);

	/*!
	 * @brief alloc_cb - колбэк для выделения памяти
	 * @param handle - указатель на "ручку"
	 * @param suggested_size - рекомендованный ОС размера буфера
	 * @param buf - структура, заполняемая считанными данными; имеет поле base -
	 * блок куда записываются данные, поле len - размер блока
	 */
	static void alloc_cb(uv_handle_t* handle,
						 size_t		  suggested_size,
						 uv_buf_t*	  buf);

	/*!
	 * @brief read_cb - колбэк, срабатывающий, если пришли новые данные от
	 * клиента
	 * @param stream - указатель на поток для чтения
	 * @param read_size - количество прочитанных байт
	 * @param buf - структура, заполняемая считанными данными
	 */
	static void read_cb(uv_stream_t*	stream,
						ssize_t			read_size,
						const uv_buf_t* buf);

	/*!
	 * @brief write_cb - колбэк, срабатывающий при записи
	 * @param requsest
	 * @param status
	 */
	static void write_cb(uv_write_t* request, int status);

	/*!
	 * @brief signal_cb - колбэк реагирующий на сигналы
	 * @param handle - указатель на объект для приёма сигнала
	 * @param signum - номер сигнала (например, SIGINT = 2, SIGTERM = 15)
	 */
	static void signal_cb(uv_signal_t* handle, int signum);

	/*!
	 * @brief signal_close_cb — колбэк, вызываемый после завершения
	 * закрытия сигнальной "ручки".
	 * @param handle - указатель на закрытую "ручку"
	 */
	static void signal_close_cb(uv_handle_t* handle);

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

	LibuvNetEngine(onNewConnetion on_new_connection,
				   onLine		  on_line,
				   onDisconnect	  on_disconnect);
	virtual ~LibuvNetEngine();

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
	 * @param handles - набор клиентских дескрипторов и соответсвующих им
	 * указателей на клиентские "ручки"
	 */
	std::unordered_map<int, uv_tcp_t*> handles;

	/*! @param client_buffers_ - соответствие "ручки" клиента и его буфера для
	 * сообщения*/
	std::map<uv_handle_t*, std::string> client_buffers_;

	/*! @param sigint_handle_ - указатели на системный обработчик сигнала
	 * SIGINT*/
	uv_signal_t* sigint_handle_;
	/*! @param sigterm_handle_ - указатели на системный обработчик сигнала
	 * SIGTERM*/
	uv_signal_t* sigterm_handle_;

	/*! @param loop_ - основной цикл событий, связывает все ассинхронные запросы
	 * и ресурсы. Хранит список открытых сокетов, активные таймеры и текущие
	 * задачи. Позволяет обрабатывать тысячи соединений в одном потоке, не
	 * блокируя выполнение программы*/
	uv_loop_t* loop_;

	/*! @param server_handle_ - указатель на объект для управления TCP
	 * ресурсом(ручка). Содержит внутри дескриптор и свзанное состояние*/
	uv_tcp_t* server_handle_;

	/*!
	 * @param ssl_ctx_ - указатель на контекст с натройками TLS(SSL) сервера:
	 * протоколы(TLS 1.2, 1.3), ключи шифрования
	 */
	SSL_CTX* ssl_ctx_;
};
