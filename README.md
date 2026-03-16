Клиент-серверный чат: сервер на C++, клиент на Qt Quick (QML) с десктопным интерфейсом

## Возможности

**Сервер**

- Многоклиентский TCP-сервер с неблокирующими сокетами
- Сетевой движок выносится за интерфейс INetEngine; доступные реализации: EpollNetEngine,AsioNetEngine, LibeventNetEngine, LibuvNetEngine
- Многопроцессность (мастер–воркеры): мастер принимает соединения и передаёт дескрипторы воркерам через Unix socketpair и передачу fd (SCM_RIGHTS); воркеры обрабатывают клиентов в своих io_context
- Связь по HTTPS и WebSocket: REST-запросы  
- Логирование в файл (подключения, отключения, ошибки) через синглтон ServerLogger
- Настраиваемый порт: --port / -p (по умолчанию 5000)
- Выбор движка: --backend / -b (по умолчанию asio)
- Корректное завершение по SIGINT/SIGTERM с закрытием сокетов

**Клиент**

- Подключение по нику и порту (диалог при нажатии «Подключиться»)
- Список сообщений
- Показ ошибок соединения в диалоге (errorOccurred → lastError)
- Отправка сообщения по кнопке «Отправить» и по Enter
- Блокировка кнопок «Подключиться» / «Отключиться» в зависимости от состояния подключения

## Архитектура

**Сервер**

- **INetEngine** — интерфейс сетевого движка (запуск, цикл событий, остановка, отправка/закрытие клиентов). Позволяет подменять реализацию (Strategy).
- **EpollNetEngine** — реализация на epoll: неблокирующий I/O, разбор сообщений по строкам, вызов колбэков при подключении, получении строки и отключении.
- **AsioNetEngine** — реализация на Boost.Asio и Beast: SSL/TLS, HTTP, WebSocket; в режиме воркера — чтение fd из IPC (readFd), assign в tcp::socket, notify_fork(io_context::fork_child), обработка в своём io_context.
- **ChatServer** — контекст: владеет движком (unique_ptr<INetEngine>), хранит список клиентов с никами, реализует протокол чата (ник, рассылка) в колбэках, пишет в лог через ServerLogger.
- **ServerLogger** — синглтон для записи в файл с меткой времени; поддерживает вывод текущей системной ошибки (logErrno).

**Клиент**

- **ChatClient** (C++) — обёртка над QTcpSocket, свойства и сигналы для QML (подключение, ник, порт, ошибки, сообщения).
- **main.qml** — интерфейс: статус, кнопки подключения, диалоги (ник/порт, ошибка), список сообщений, ввод и отправка по Enter.

## Требования

- C++17 (сервер), компилятор с поддержкой POSIX (Linux)
- Qt 5.15+ (модули: Core, Network, Quick, QuickControls2)
- CMake 3.16+
- Для бэкенда **asio**: Boost (Asio, Beast), OpenSSL
- Для бэкендов **libevent** / **libuv**: соответствующие библиотеки

## Сборка и запуск

**Сервер**

```
cd server
mkdir build && cd build
cmake ..
make
```

**Примеры запуска сервера**

```
./server
./server --port 6000
./server -p 6000
./server --backend epoll
./server --backend epoll --port 6000
./server -b epoll -p 7000
./server -b asio -p 5000
```

**Клиент**

```
cd client
qmake
make
./client
```

## Структура проекта

```
├── server/ 
│ ├── INetEngine.hpp 
│ ├── EpollNetEngine.hpp 
│ ├── EpollNetEngine.cpp 
│ ├── AsioNetEngine.hpp 
│ ├── AsioNetEngine.cpp 
│ ├── LibeventNetEngine.hpp 
│ ├── LibeventNetEngine.cpp 
│ ├── LibuvNetEngine.hpp 
│ ├── LibuvNetEngine.cpp 
│ ├── chatServer.hpp 
│ ├── chatServer.cpp 
│ ├── ServerLogger.hpp 
│ ├── ServerLogger.cpp 
│ └── main.cpp 
├── client/ 
│ ├── ChatClient.hpp 
│ ├── ChatClient.cpp 
│ ├── main.cpp  
│ └── main.qml 
└── README.md
```