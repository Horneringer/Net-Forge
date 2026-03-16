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
 * - <nlohmann/json.hpp> - для работы с форматом данных JSON
 * - <boost/beast/core.hpp> - для работы с сетевыми протоколами HTTP
 * и WebSocket поверх Boost.Asio
 * - <boost/beast/http.hpp> - инструменты для работы с протоколом HTTP
 * - <boost/beast/ssl.hpp> - для реализации защищенного соединения поверх HTTP
 * - <boost/beast/websocket.hpp> - для реализации протокола WebSocket,
 * работающего поверх TCP
 * - <boost/beast/websocket/ssl.hpp> - реализации безопасных
 * WebSocket-соединений (wss://)
 * - <nlohmann/json.hpp> - работы с данными в формате JSON
 */

#include "INetEngine.hpp"
#include "ServerLogger.hpp"

#include <boost/asio.hpp>
#include <boost/asio/signal_set.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/ssl/stream.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <deque>
#include <nlohmann/json.hpp>
#include <queue>
#include <set>
#include <thread>
#include <unordered_set>

namespace ssl	= boost::asio::ssl;
namespace beast = boost::beast;
namespace http	= beast::http;
namespace ws	= beast::websocket;

/*! алиас сокета протокола tcp*/
using boost::asio::ip::tcp;
/*! алиас обёртки ssl над сокетом tcp*/
using SslSocket = ssl::stream<tcp::socket>;
/*! алиас обёртки websocket-соединения над ssl сокетом*/
using WsStream	= beast::websocket::stream<SslSocket>;

/*!
 * @brief The StoredMessage struct - структура сообщения клиента
 */
struct StoredMessage
{
	uint64_t	id;
	std::string nickname;
	std::string text;
};

/*! Определена в main.cpp. Используется для приёма дескриптора от мастер
 * процесса по Unix-сокету*/
extern ssize_t readFd(int ipc_socket, void* buf, ssize_t buf_len, int* fd);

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
	 * @brief runWorker - метод асинхронной обработки соединений из
	 * воркер-процесса
	 * @param ipc_fd - дескриптор Unix-сокета
	 */
	void runWorker(int ipc_fd) override;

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

	/*!
	 * @brief startHttpRead - асинхронный метод чтения HTTP запроса
	 * @param socket - клиентский сокет
	 */
	void startHttpRead(const std::shared_ptr<SslSocket>& socket);

	/*!
	 * @brief buildHttpResponse - формирование статуса и тела ответа
	 * @param method - тип запроса
	 * @param target - путь запроса
	 * @param body - тело запроса
	 * @return
	 */
	std::pair<std::string, std::string> buildHttpResponse(
	  const std::string& method,
	  const std::string& target,
	  const std::string& body);

	/*!
	 * @brief startWebSocketSession - метод запуска websocket сессии
	 * @param fd - дескриптор клиента
	 */
	void startWebSocketSession(int fd);

	/*!
	 * @brief handleFirstRequest - метод разбора первого HTTP‑запроса через
	 * Beast
	 * @param socket - ssl сокет
	 */
	void handleFirstRequest(const std::shared_ptr<SslSocket>& socket);

	/*!
	 * @brief scheduleNextWebSocketRead - метод запускающий чтение из Websocket
	 * и или откладывающий его, если очередь на запись не пуста
	 * @param fd - дескриптор клиента
	 */
	void scheduleNextWebSocketRead(int fd);

	/*!
	 * @brief doNextWsWrite - метод отправляет пачку данных из очереди и в
	 * колбэке решает: отправить следующий или закончить
	 * @param fd - дескриптор клиента
	 * @param ws - Websocket соединение
	 */
	void doNextWsWrite(int fd, const std::shared_ptr<WsStream>& ws);

	/*!
	 * @brief startReceivingFds - метод приёма дескрипторов клиента от
	 * мастер-процесса в отдельном потоке; запуск основного цикла событий
	 * @param ipc_fd - дескриптор Unix-сокета
	 */
	void startReceivingFds(int ipc_fd);

	/*!
	 * @brief onClientFdReceived - метод обработки принятого по IPC клиентского
	 * дескриптора
	 * @param fd - дескриптор клиента
	 */
	void onClientFdReceived(int fd);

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

	/*! @param sessions_ - отображение номера сессии в имя/ник*/
	std::map<std::string, std::string> sessions_;

	/*! @param nicknames_ - занятые ники*/
	std::set<std::string> nicknames_;

	/*! @param session_id_counter_ - атомарный счетчик для сессий*/
	std::atomic<uint64_t> session_id_counter_{0};

	/*! @param ws_nicknames_ - WebSocket и связанное с ним имя/ник*/
	std::map<std::shared_ptr<WsStream>, std::string> ws_nicknames_;

	/*! @param messages_ - двусторонняя очередь для сообщений*/
	std::deque<StoredMessage> messages_;

	/*! @param атомарный счетчик сообщений*/
	std::atomic<uint64_t> message_id_counter_{0};

	/*! @param ws_clients_ - дескриптор клиента и соответствующий ему
	 * WebSocket*/
	std::unordered_map<int, std::shared_ptr<WsStream>> ws_clients_;

	/*! @param write_queue - очередь сообщений для дескриптора*/
	std::unordered_map<int, std::queue<std::string>> write_queues;

	/*! @param ws_write_in_progress_ - флаг состояния записи для дескриптора*/
	std::unordered_map<int, bool> ws_write_in_progress_;

	/*! @param ws_pending_read_ - набор дескрипторов, которые ожидают чтения*/
	std::unordered_set<int> ws_pending_read_;

	int server_fd_;
};
