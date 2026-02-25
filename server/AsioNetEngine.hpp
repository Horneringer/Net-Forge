#pragma once

/*!
 * @file AsioNetEngine.hpp
 * @brief Серверный движок, реализованный с помощью библиотеки Boost::Asio
 *
 * @section includes Подключаемые заголовки
 * - <boost/asio.hpp> - для подключения библиотеки Boost
 * - <boost/asio/signal_set.hpp> - для асинхронной обработки сигналов
 * - <boost/asio/ssl.hpp> - для поддержки SSL/TLS
 * - <boost/asio/ssl/stream.hpp> - для реализации защищенного соединения поверх
 * TCP
 */

#include "INetEngine.hpp"
#include "ServerLogger.hpp"

#include <boost/asio.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/ssl/stream.hpp>

/*! @namespace алиас сокета протокола tcp*/
using boost::asio::ip::tcp;
namespace ssl	= boost::asio::ssl;
using SslSocket = ssl::stream<tcp::socket>;

class AsioNetEngine : public INetEngine
{
public:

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

	AsioNetEngine(onNewConnetion on_new_connection,
				  onLine		 on_line,
				  onDisconnect	 on_disconnect);

	virtual ~AsioNetEngine();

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

	/*! @brief startAccept - запуск ожидания новых подключений в асинхронном
	 * режиме*/
	void startAccept();
	/*!
	 * @brief startRead - асинхронный метод чтения из сокета
	 * @param socket - клиентский сокет
	 */
	void startRead(const std::shared_ptr<SslSocket>& socket);

	/*! @param переменные для хранения типов колбэков*/
	onNewConnetion on_new_connection_;
	onLine		   on_line_;
	onDisconnect   on_disconnect_;

	/*! @param client_sockets_ - отображение дескриптора в SSL сокет клиента
		умный умный указатель позволяет использовать ссылки на объект в разных
	   местах, например в колбэках, не беспокоясь за время его жизни*/
	std::unordered_map<int, std::shared_ptr<SslSocket>> client_sockets_;

	/*! @param io_context_ - цикл событий, куда приходят все отслеживаемые
	 * асинхронные операции*/
	std::unique_ptr<boost::asio::io_context> io_context_;

	/*! @param clients_buffers_ - соответствие дескриптора и буфера клиента*/
	std::map<int, boost::asio::streambuf> clients_buffers_;

	/*! @param acceptor - серверный сокет, асинхронно принимает входящие
	 * соединения и выдает новые сокеты для каждого клиента*/
	std::unique_ptr<boost::asio::ip::tcp::acceptor> acceptor_;

	/*! @param ssl_ctx_ - хранилище настроек SSL/TLS (сертификат, ключ,
	 * протоколы)*/
	std::unique_ptr<ssl::context> ssl_ctx_;

	/*! @param signals_ - указатель на объект, который подписывается на
	 * сигналы*/
	std::unique_ptr<boost::asio::signal_set> signals_;
};
