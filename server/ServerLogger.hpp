#pragma once

/*!
 * @file ServerLogger.hpp
 * @brief Реализация логгера чата
 *
 * @section includes Подключаемые заголовки
 * - <chrono> - для точного измерения времени, работы с временными интервалами
 * - <iomanip> - для форматирования данных при вводе и выводе в потоки
 * - <sstream> - библиотека потокового ввода-вывода, работающая со строками в
 * памяти
 * <fstream> - библиотека для работы с файловыми потоками
 */

#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

class ServerLogger
{
public:

	/*!
	 * @brief getInstance - метод создания экземпляра логгера
	 * @return единственный на всё приложение экземпляр
	 */
	static ServerLogger& getInstance();

	//запрет конструктора копирования и оператора присваивания
	ServerLogger(const ServerLogger&)			 = delete;
	ServerLogger& operator=(const ServerLogger&) = delete;

	/*!
	 * @brief log - метод, который пишет строку с меткой времени и сбрасывает
	 * буфер
	 * @param logText - текст лога
	 */
	void log(const std::string logText);

private:

	//приватный конструктор исключает возможность создания объекта снаружи
	ServerLogger();
	~ServerLogger();

	/*!
	 * @brief currentTime - метод формирования текущей даты и времени
	 * логгирования в формате "%Y-%m-%d %H:%M:%S"
	 * @return - строка с датой и временем
	 */
	std::string currentTime() const;

	/*! @param log_file - переменная для записи в файл логов. При уничтожении
	 * объекта ServerLogger, деструктор std::ofstream самостоятельно закрывает
	 * файл*/
	std::ofstream log_file;
};
