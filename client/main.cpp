#include "ChatClient.hpp"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

int main(int argc, char* argv[])
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
	QGuiApplication app(argc, argv);

	//создание объекта клиента
	ChatClient chatclient;

	QQmlApplicationEngine engine;

	//передача указателя на клиент в QML через контекст
	engine.rootContext()->setContextProperty("chatClient", &chatclient);

	const QUrl url(QStringLiteral("qrc:/main.qml"));
	QObject::connect(
	  &engine,
	  &QQmlApplicationEngine::objectCreated,
	  &app,
	  [url](QObject* obj, const QUrl& objUrl) {
		  if (!obj && url == objUrl)
			  QCoreApplication::exit(-1);
	  },
	  Qt::QueuedConnection);
	engine.load(url);

	return app.exec();
}
