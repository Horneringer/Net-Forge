#pragma once

/*!
 * @file ChatClient.hpp
 * @brief Клиент для чата
 *
 * @section includes Подключаемые заголовки
 * - <QSslSocket> - для создания защищенных SSL/TLS соединений
 * - <QTcpSocket> - для создания соединения клиента и сервера, работающего по
 * протоколу TCP
 */

#include <QObject>
#include <QSslSocket>
#include <QTcpSocket>
#include <QTimer>

/*!
 * @brief ChatClient - класс клиента. Подключение к серверу с помощью
 * QTcpSocket. Отправляет/принимает и обрабатывает сообщения для для дальнейшего
 * отображения
 */
class ChatClient : public QObject
{
	Q_OBJECT

	/*!
	 * @property connected - свойство, отвечающее за состояние клиента(подключён
	 * READ isConnected — метод, который возвращает текущее значение.
	 * NOTIFY connectedChanged — сигнал, который нужно вызывать при
	 * каждом изменении состояния, чтобы QML обновил привязки к этому свойству.
	 */
	Q_PROPERTY(bool connected READ isConnected NOTIFY connectionChanged)

	/*!
	 * @property nickname - имя/ник клиента при подключении
	 * nicknameChanged - сигнал, реагирующий на изменение значения
	 */
	Q_PROPERTY(QString nickname READ getNickname WRITE setNickname NOTIFY
				 nicknameChanged)

	/*! @property  port - свойство порта сервера в QML*/
	Q_PROPERTY(quint16 port READ getPort WRITE setPort NOTIFY portChanged)

	/*! @property lastError - свойство содержащее текст ошибки для отображения в
	 * UI*/
	Q_PROPERTY(QString lastError READ getLastError NOTIFY lastErrorChanged)

public:

	ChatClient(QObject* parent = nullptr);
	~ChatClient();

	/*!
	 * @brief isConnected - состояние клиента
	 * @return true, если подключен, иначе false
	 */
	bool isConnected() const;

	/*!
	 * @brief connectToServer - метод для подключение к серверу чата
	 * @param host - адрес сервера
	 * @param port - номер порта, на котором слушает сервер, если не задан явно
	 * используется значение по умолчанию
	 */
	Q_INVOKABLE void connectToServer(const QString& host, quint16 port = 0);

	/*!
	 * @brief disconnectFromServer - отключение от сервера
	 */
	Q_INVOKABLE void disconnectFromServer();

	/*!
	 * @brief sendMessage - метод отправки сообщения
	 * @param text - текст сообщения
	 */
	Q_INVOKABLE void sendMessage(const QString& text);

	/*!
	 * @brief getNickname - получение имени/ника клиента
	 * @return имя/ник клиента
	 */
	QString getNickname() const;

	/*!
	 * @brief setNickname - установка имени/ника клиента
	 * @param nickname - имя/ник клиента
	 */
	void setNickname(const QString& nickname);

	/*!
	 * @brief getPort - получение порта сервера
	 * @return порт
	 */
	quint16 getPort() const;

	/*!
	 * @brief setPort - установка порта
	 * @param port - значение порта сервера
	 */
	void setPort(quint16 port);

	/*!
	 * @brief getLastError - получить содержание последней ошибки
	 * @return текст ошибки
	 */
	QString getLastError() const;

signals:

	void messageReceived(const QString& text);
	void connectionChanged(bool connected);
	void errorOccurred(const QString& text);
	void nicknameChanged();
	void portChanged(quint16 port);
	void lastErrorChanged();

public slots:

	/*!
	 * @brief onConnected - слот, срабатывающий при подключении клиента
	 */
	void onConnected();

	/*!
	 * @brief onConnected - слот, срабатывающий при отключении клиента
	 */
	void onDisconnected();

	/*!
	 * @brief onReadyRead - слот построчного чтения и разбора сообщения
	 */
	void onReadyRead();

private slots:

	/*!
	 * @brief onErrorOccurred - слот, реагирующий на возникновение ошибки на
	 * дескрипторе
	 */
	void onErrorOccurred(QAbstractSocket::SocketError);
	/*!
	 * @brief ignoreSslErrors - слот, инициирующей игнорирование ошибок ssl
	 */
	void ignoreSslErrors(const QList<QSslError>&);

private:

	/*!
	 * @brief setLastError - установка текста ошибки в поле класса
	 * @param text - текст ошибки
	 */
	void setLastError(const QString& text);

	/*! @param is_connected - флаг подключения клиента*/
	bool is_connected = false;

	/*! @param client_fd - указатель на ssl сокет клиента*/
	// QTcpSocket* client_fd;
	QSslSocket* client_fd;

	/*! @param read_buffer - буфер для накопления данных между вызывами*/
	QByteArray read_buffer;

	/*! @param clientNickname - имя/ник подключившегося клиента*/
	QString clientNickname;

	/*! @param server_port - порт сервера по умолчанию*/
	quint16 server_port = 5000;

	/*! @param last_error - строка для хранения последней ошибки*/
	QString last_error;
};
