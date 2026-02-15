#include "ServerLogger.hpp"

ServerLogger::ServerLogger()
{
	//открыть файл на дозапись
	log_file.open("server.log", std::ios::app);

	//проверка успешного открытия
	if (log_file.is_open())
		log_file << "[" << currentTime() << "]"
				 << "Логирование начато" << std::endl;
	//сброс буфера в файл
	log_file.flush();
}

ServerLogger::~ServerLogger() {}

std::string ServerLogger::currentTime() const
{
	//текущее время от системных часов
	auto now  = std::chrono::system_clock::now();
	//целое число секунд с 1 января 1970, UTC
	auto time = std::chrono::system_clock::to_time_t(now);

	//указатель на структуру tm, где время уже разложено по полям: год, месяц,
	//день, часы, минуты, секунды и т.д., уже в локальной временной зоне
	std::tm*		   tm = std::localtime(&time);
	//поток вывода в строку.
	std::ostringstream oss;
	//записывается время из tm в заданном формате
	oss << std::put_time(tm, "%Y-%m-%d %H:%M:%S");

	//результат с виде строки
	return oss.str();
}

void ServerLogger::log(const std::string logText)
{
	if (log_file.is_open())
	{
		log_file << "[" << currentTime() << "]" << logText << std::endl;
		log_file.flush();
	}
}

void ServerLogger::logErrno(const std::string& context)
{
	// std::error_code - пара: код и категорию ошибки
	std::error_code ec(errno, std::generic_category());
	//получение описания конкретного кода в категории
	log(context + ": " + ec.message() + "\n");
}

ServerLogger& ServerLogger::getInstance()
{
	/*!
	 * При первом вызове ServerLogger::getInstance() создаётся один раз объект
	 * ServerLogger. Все последующие вызовы просто возвращают ссылку на него
	 */
	static ServerLogger instance;
	return instance;
}
