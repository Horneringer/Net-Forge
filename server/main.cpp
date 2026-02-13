#include "ServerLogger.hpp"
#include "chatServer.hpp"

#include <iostream>

using namespace std;

int main(int argc, char* argv[])
{
	//получение ссылки на единственный объект логгера
	ServerLogger& logger = ServerLogger::getInstance();

	/*! @note - форматы запуска сервера
	 * ./server              порт по умолчанию 5000
	 * ./server --port 6000  явно заданный порт
	 * ./server -p 7000      краткая форма
	 */

	//значение порта сервера по-умолчанию
	uint16_t port = 5000;

	//рабор аргументов командной строки
	for (int i = 1; i < argc; ++i)
	{
		std::string arg = argv[i];

		//если встретили --port или -p
		if (arg == "--port" || arg == "-p")
		{
			//если данный аргументявляется последним, то значение порта не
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
		//если запись некорректна
		else
		{
			std::cerr << "Неизвестный аргумент: " << arg << "\n";
			std::cerr << "Использование: " << argv[0]
					  << " [--port|-p <порт>]\n";
			return 1;
		}
	}
	logger.log("Старт сервера...\n");
	chatServer chatServer;

	//при ошибке старта - выход
	if (!chatServer.startServer(port))
		return 1;
	chatServer.run();
	return 0;
}
