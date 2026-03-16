#include "chatServer.hpp"

#include "EpollNetEngine.hpp"
#include "ServerLogger.hpp"

chatServer::chatServer() {}

chatServer::~chatServer() {}

bool chatServer::startServer(uint16_t port)
{
	//проверяем, что в контекст уже передали движок через setEngine
	if (!engine_)
		return false;
	//вызов идёт по указателю на интерфейс (INetEngine). Реально лежит объект
	//конкретного типа движка, поэтому вызывается нужная реализация, в
	//которой выполняется socket/bind/listen и заполняется server_fd_ внутри
	//движка
	engine_->startServer(port);
	if (engine_->getServerFd() < 0)
		return false;
	return true;
}

void chatServer::run()
{
	if (!engine_)
		ServerLogger::getInstance().log("Движок не установлен");
	engine_->run();
}

bool chatServer::runWorker(int ipc_fd)
{
	if (!engine_)
	{
		ServerLogger::getInstance().log("Движок не установлен");
		return false;
	}
	engine_->runWorker(ipc_fd);
	return true;
}

void chatServer::stopServer()
{
	if (!engine_)
		return;
	ServerLogger::getInstance().log("Cервер  остановлен");
	engine_->stopServer();
}

int chatServer::getServerFd()
{
	return engine_->getServerFd();
}

void chatServer::setEngine(std::unique_ptr<INetEngine> concrete_engine)
{
	//устанавливаем в контекст конкретный движок
	engine_ = std::move(concrete_engine);
}

void chatServer::handleNewConnection(int fd)
{
	//после срабатывания accept и получении дескриптора клиента создаётся и
	//заполняется его структура
	//структура добавляется в список
	ClientInfo client;

	client.client_fd = fd;
	client.line.clear();
	client.nickname.clear();
	clients.push_back(client);

	ServerLogger::getInstance().log("Клиент подключился");
}

void chatServer::handleOnLine(int fd, const std::string& message)
{
	//ищем нужную структуру клиента по дескриптору
	auto it = std::find_if(
	  clients.begin(),
	  clients.end(),
	  [fd](const ClientInfo& clInf) { return clInf.client_fd == fd; });

	//если не нашли - выход
	if (it == clients.end())
		return;

	//сохраняем информацию о найденном клиенте
	ClientInfo& client = *it;

	//первое сообщение = имя/ник
	if (client.nickname.empty())
	{
		client.nickname			   = message;
		std::string connect_notify = client.nickname + " подключился\n";

		//информируем всех о новом клиенте
		for (auto it = clients.begin(); it != clients.end();)
		{
			if (!engine_->sendToClient(it->client_fd, connect_notify))
			{
				//при ошибке закрываем соединение
				ServerLogger::getInstance().logErrno("sendToClient");
				engine_->closeClient(it->client_fd);
				it = clients.erase(it);
			}
			else
			{
				it++;
			}
		}
	}
	else
	{
		//формат сообщения имя: текст
		std::string full_message = client.nickname + ": " + message + "\n";
		//рассылка полученного сообщения всем клиентам, кроме
		//отправителя
		for (auto it = clients.begin(); it != clients.end();)
		{
			if (it->client_fd == fd)
			{
				it++;

				continue;
			}

			if (!engine_->sendToClient(it->client_fd, full_message))
			{
				//при ошибке закрываем соединение
				ServerLogger::getInstance().logErrno("sendToClient");
				engine_->closeClient(it->client_fd);
				it = clients.erase(it);
			}
			else
				it++;
		}
	}
}

void chatServer::handleDisconnection(int fd)
{
	//ищем нужную структуру клиента по дескриптору
	auto it = std::find_if(
	  clients.begin(),
	  clients.end(),
	  [fd](const ClientInfo& clInf) { return clInf.client_fd == fd; });

	//если не нашли - выход
	if (it == clients.end())
		return;

	ClientInfo& client = *it;

	std::string disconnect_notify = client.nickname + " отключился\n";

	//рассылка оповещения об отключении клиента
	for (auto it_broadcast = clients.begin(); it_broadcast != clients.end();)
	{
		if (it_broadcast->client_fd == fd)
		{
			++it_broadcast;
			continue;
		}

		if (!engine_->sendToClient(it_broadcast->client_fd, disconnect_notify))
		{
			ServerLogger::getInstance().log("sendToClient");
			engine_->closeClient(it_broadcast->client_fd);
			it_broadcast = clients.erase(it_broadcast);
		}
		else
		{
			++it_broadcast;
		}
	}
	clients.erase(it);

	ServerLogger::getInstance().log("Клиент отключился");
}
