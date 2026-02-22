#include "ChatClient.hpp"

ChatClient::ChatClient(QObject* parent)
	: QObject(parent),
	  client_fd(nullptr)
{
	last_error.clear();

	//создание объекта сокета, QObject является родителем
	client_fd = new QSslSocket(this);
	// client_fd = new QTcpSocket(this);

	connect(client_fd, &QTcpSocket::connected, this, &ChatClient::onConnected);
	connect(client_fd,
			&QTcpSocket::disconnected,
			this,
			&ChatClient::onDisconnected);

	connect(client_fd, &QTcpSocket::readyRead, this, &ChatClient::onReadyRead);

	//подключение сигнала об ошибке сокета к слоту onErrorOccurred.
	connect(client_fd,
			&QAbstractSocket::errorOccurred,
			this,
			&ChatClient::onErrorOccurred);

	//при любых ошибках SSL во время "рукопожатия" продолжить соединение(если
	//вдруг самоподписанный сертификат не прошёл проверку)
	// qOverload - указывает компилятору на нужный вариант перегрузки сигнала
	connect(client_fd,
			qOverload<const QList<QSslError>&>(&QSslSocket::sslErrors),
			this,
			&ChatClient::ignoreSslErrors);
}

ChatClient::~ChatClient() {}

bool ChatClient::isConnected() const
{
	return is_connected;
}

void ChatClient::connectToServer(const QString& host, quint16 port)
{
	quint16 use_port = port;
	if (port == 0)
		//установить значение порта по умолчанию из класса
		use_port = server_port;

	//если явно указали ошибочный порт
	// connectToServer("127.0.0.1", 0) или connectToServer("127.0.0.1", 7000) -
	// ошибка!
	if (use_port == 0 || use_port > 65535)
	{
		emit errorOccurred(tr("Некорректный порт: %1").arg(use_port));
		return;
	}

	// client_fd->connectToHost(host, use_port);
	//при подключение инициировать ssl "рукопожатие" с сервером
	client_fd->connectToHostEncrypted(host, use_port);
}

void ChatClient::disconnectFromServer()
{
	if (!client_fd || !is_connected)
		return;

	client_fd->disconnectFromHost();

	// NOTE: закрывает соединение по таймауту, если оно не закрылось сразу;
	// костыль для реализации сервера на libuv
	QTimer::singleShot(1, this, [this]() {
		if (client_fd
			&& client_fd->state() != QAbstractSocket::UnconnectedState)
			client_fd->abort();
	});
}

void ChatClient::sendMessage(const QString& text)
{
	//если сокет не создан или подключение отсутствует - выход
	if (!client_fd || !is_connected)
		return;
	QByteArray data = (text + QChar('\n')).toUtf8();
	client_fd->write(data);
}

QString ChatClient::getNickname() const
{
	return clientNickname;
}

void ChatClient::setNickname(const QString& nickname)
{
	if (clientNickname == nickname)
		return;

	clientNickname = nickname;

	emit nicknameChanged();
}

quint16 ChatClient::getPort() const
{
	return server_port;
}

void ChatClient::setPort(quint16 port)
{
	if (server_port == port)
		return;

	server_port = port;
	emit portChanged(server_port);
}

QString ChatClient::getLastError() const
{
	return last_error;
}

void ChatClient::onConnected()
{
	//переключение флага состояния
	is_connected = true;

	//вызов сигнала для обновления интерфейса на стороне QML
	emit connectionChanged(is_connected);

	//при подключении отправляем серверу указанное имя/ник клиента

	if (!clientNickname.isEmpty())
		sendMessage(clientNickname);
}

void ChatClient::onDisconnected()
{
	is_connected = false;
	emit connectionChanged(is_connected);
}

void ChatClient::onReadyRead()
{
	//закидываем в буфер все данные из сокета
	read_buffer += client_fd->readAll();

	int pos;
	//поиск позиции символа переноса строки
	while ((pos = read_buffer.indexOf('\n')) >= 0)
	{
		//формируем сообщение, записывая подстроку до переноса
		QByteArray line = read_buffer.left(pos);
		//удаление подстроки
		read_buffer.remove(0, pos + 1);

		//если сообщение не пустое
		if (!line.isEmpty())
			//вызов сигнала об отправке
			emit messageReceived(QString::fromUtf8(line));
	}
}

void ChatClient::onErrorOccurred(QAbstractSocket::SocketError)
{
	const QString err = client_fd->errorString();
	setLastError(err);

	//сигнал о возникновении ошибки, по нему QML отобразит диалог с текстом
	emit errorOccurred(client_fd->errorString());
}

void ChatClient::ignoreSslErrors(const QList<QSslError>&)
{
	client_fd->ignoreSslErrors();
}

void ChatClient::setLastError(const QString& text)
{
	if (last_error == text)
		return;
	last_error = text;

	//сигнал по которому интерфейс будет обновлять свойство
	// lastError(актуализирует свойство chatClient.lastError)
	emit lastErrorChanged();
}
