#include "AsioNetEngine.hpp"
#include "EpollNetEngine.hpp"
#include "LibeventNetEngine.hpp"
#include "LibuvNetEngine.hpp"
#include "ServerLogger.hpp"
#include "chatServer.hpp"

#include <iostream>

using namespace std;

namespace
{
ServerLogger& logger = ServerLogger::getInstance();

} // namespace

int main(int argc, char* argv[])
{
	/*! @note - форматы запуска сервера
	 * ./server              порт по умолчанию 5000
	 * ./server --port 6000  явно заданный порт
	 * ./server -p 7000      краткая форма
	 */

	//значение порта сервера по умолчанию
	uint16_t port = 5000;

	//значение движка по умолчанию
	std::string backend = "asio"; /*"libevent";*/

	//рабор аргументов командной строки
	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];

		//если встретили --port или -p
		if (arg == "--port" || arg == "-p")
		{
			//если данный аргумент является последним, то значение порта не
			//указано
			if (i + 1 >= argc)
			{
				std::cout << "Флаг " << arg << "требует значение порта"
						  << std::endl;
				return 1;
			}

			/*!
			 * перевод порта из строки в тип long
			 * port_str - указатель на начало строки
			 * endptr - указатель на первый символ после прочитанного числа
			 * основание системы счисления - десятичная
			 *
			 * strtol читает начальное числовое префикс, сохраняя его в value,
			 * endptr в итоге указывает на '\0', либо на первый символ после
			 * префикса, если он есть
			 *
			 * @note при argv[++i] индекс становится равен 2, а на следующей
			 * итерации после ++i i==3 - выход их цикла
			 */
			const char* port_str = argv[++i];
			char*		endptr	 = nullptr;
			long		value	 = std::strtol(port_str, &endptr, 10);

			//если после конца строки что-то кроме "\0" или значение порта не
			//корректно
			if (*endptr != '\0' || value <= 0 || value > 65535)
			{
				std::cout << "Некорректный порт" << port_str << std::endl;
				return 1;
			}

			//кастуем long в uint16_t
			port = static_cast<uint16_t>(value);
		}
		//если встретили --backend или -b
		else if (arg == "--backend" || arg == "-b")
		{
			if (i + 1 >= argc)
			{
				std::cout << "Флаг " << arg
						  << " требует значение серверного движка" << std::endl;
				return 1;
			}

			//сохраняем следующий аргумент
			std::string next = argv[++i];

			//если он пуст или начинается с '-'
			if (next.empty() || next[0] == '-')
			{
				std::cout << "Флаг " << arg
						  << " требует значение серверного движка" << std::endl;
				return 1;
			}
			//переходим к следующему аргументу и сохраняем
			backend = next;
		}
		//если запись некорректна
		else
		{
			std::cerr << "Неизвестный аргумент: " << arg << "\n";
			std::cerr << "Использование: " << argv[0]
					  << "[--backend|-b <движок>]"
					  << " [--port|-p <порт>]\n";
			return 1;
		}
	}

	chatServer chatServer;

	logger.log("Старт сервера...");

	//объявление колбэков
	//лямбда «привязана» к объекту chatServer по ссылке
	//при вызове колбэка движок передаёт нужные аргументы в каждую
	auto onNewConnection = [&chatServer](int fd) {
		chatServer.handleNewConnection(fd);
	};

	auto onLine = [&chatServer](int fd, const std::string& line) {
		chatServer.handleOnLine(fd, line);
	};

	auto onDisconnect = [&chatServer](int fd) {
		chatServer.handleDisconnection(fd);
	};

	//установка конкретной реализации серверного движка
	//конструирование умного указателя на объект и установка колбэков на события

	//устанавливаем движок для сервера в зависимости от аргумента
	if (backend == "epoll")
	{
		chatServer.setEngine(std::make_unique<EpollNetEngine>(onNewConnection,
															  onLine,
															  onDisconnect));
	}
	else if (backend == "libevent")
	{
		chatServer.setEngine(
		  std::make_unique<LibeventNetEngine>(onNewConnection,
											  onLine,
											  onDisconnect));
	}
	else if (backend == "libuv")
	{
		chatServer.setEngine(std::make_unique<LibuvNetEngine>(onNewConnection,
															  onLine,
															  onDisconnect));
	}
	else if (backend == "asio")
	{
		chatServer.setEngine(std::make_unique<AsioNetEngine>(onNewConnection,
															 onLine,
															 onDisconnect));
	}
	else
	{
		std::cerr << "Неизвестный аргумент: ";
		std::cerr << "Использование: " << argv[0] << "[--backend|-b <движок>]"
				  << " [--port|-p <порт>]\n";
		return 1;
	}

	//при ошибке старта - выход
	if (!chatServer.startServer(port))
		return 1;

	chatServer.run();
	return 0;
}
