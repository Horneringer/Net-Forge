#pragma once

/*!
 * @file ServerLogger.hpp
 * @brief Реализация логгера чата
 *
 * @section includes Подключаемые заголовки
 * - <chrono> - для точного измерения времени, работы с временными интервалами
 * - <fstream> - библиотека для работы с файловыми потоками
 * - <iomanip> - для форматирования данных при вводе и выводе в потоки
 * - <sstream> - библиотека потокового ввода-вывода, работающая со строками в
 * памяти
 * - <system_error> - для унифицированного представления и обработки ошибок
 * низкоуровневых системных вызовов
 */

#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <system_error>

/*!
 * @brief ServerLogger - класс, использующийся для логирования состояния и
 * ошибок во время работы сервера. Реализован через Singleton
 */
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

	/*!
	 * @brief logErrno - метод, реализующий потокобезопасный способ получения
	 * ошибки
	 * @param context - контекст системного вызова
	 */
	void logErrno(const std::string& context);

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
