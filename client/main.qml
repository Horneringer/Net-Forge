import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Controls 2.15

Window {

    //флаг отслеживающий изменение имени/ника клиента
    property bool nicknameChosen: false

    width: 640
    height: 480
    visible: true
    title: qsTr("ChatClient")

    color: "#16202A"

    //функция откравки сообщения
    function sendMessageIfNotEmpty()
    {
        //сохраняем то, что отправили
        var text = messageInput.text
        if(text.length === 0)
            return

        //отправка сообщения и очистка поля
        chatClient.sendMessage(messageInput.text)
        messageInput.text = ""

        //сразу же отображаем своё сообщение, добавляя его в модель
        messagesModel.append({"msg" : chatClient.nickname + ": " + text,
                              "displayText" : text,
                              "isOwn" : true
                             })

        messageInput.forceActiveFocus()
        }

        Column
        {
            id: topBar
            //вертикальный отступ между компонентами
            spacing: 10

            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right

            //отступ 15 пикселей от каждого края родителя
            anchors.margins: 15
            Text {
                id: connectStatus

                //проверка состояния свойства через класс в С++(механизм Q_PROPERTY)
                text: chatClient.connected ? qsTr("Подключено") : qsTr("Не подключено")
                color: "white"
            } //connectStatus
                Row
                {
                    spacing: 10
                    Button
                    {
                        text: "Подключиться"
                        //кнопка активна только когда не подключены
                        enabled: !chatClient.connected
                        //подключение к серверу
                        onClicked: nicknameDialog.open()

                        background: Rectangle{
                            radius: 8
                            color: sendBtn.down ? "#d0d0d0" : "#e0e0e0"
                        }
                    }

                    Button
                    {
                        text: "Отключиться"
                        //кнопка активна только когда подключены
                        enabled: chatClient.connected
                        //отключение от сервера
                        onClicked: chatClient.disconnectFromServer()

                        background: Rectangle{
                            radius: 8
                            color: sendBtn.down ? "#d0d0d0" : "#e0e0e0"
                        }
                    }
                }
        } //topBar

            //диалог ввода имени клиента
            Dialog
            {
                id: nicknameDialog
                title: "Введите имя или ник"
                modal: true
                standardButtons: Dialog.Ok | Dialog.Cancel
                anchors.centerIn: parent

                contentItem: Column{
                    spacing: 8
                    TextField {
                        id: nicknameField
                        placeholderText: "Имя/Ник..."
                        width: 200

                        background: Rectangle{
                            radius: 8
                            color: "white"
                            border.color: "#cccccc"
                        }
                    } //nicknameField

                    TextField {
                        id: portField
                        placeholderText: "Порт (по умолчанию 5000)"
                        width: 200
                        //разрешён ввод только цифр
                        inputMethodHints: Qt.ImhDigitsOnly
                        //изначально выставляется значение определнное в классе клиента
                        text: chatClient.port

                        background: Rectangle{
                            radius: 8
                            color: "white"
                            border.color: "#cccccc"
                        }
                    } //portField
                }
                //при нажатии ОК
                onAccepted:
                {
                    if(nicknameField.text.length === 0)
                        return

                    var port = parseInt(portField.text, 10)
                    if(isNaN(port) || port <=0 || port > 65535)
                    {
                        //TODO: заменить на MessageDialog с сообщением
                        console.log("Некорректный порт", portField.text)
                        return
                    }

                    //запись имени/ника в переменную С++(которая указана в Q_PROPERTY)
                    chatClient.nickname = nicknameField.text
                    //запись порта в переменную С++
                    chatClient.port = port
                    //подключение к серверу, порт получается из свойства
                    chatClient.connectToServer("127.0.0.1")
                    nicknameChosen = true
                }

                onRejected:
                {
                    nicknameDialog.close()
                }
            } //nicknameDialog

            //диалог для отображения ошибки
            Dialog
            {
                id: errorDialog
                title: "Ошибка"
                modal: true
                standardButtons: Dialog.Ok
                anchors.centerIn: parent

                width: Math.min(parent.width * 0.8, 200)

                Text{
                    //актуальный текст берётся из свойства Q_PROPERTY
                    text: chatClient.lastError
                    //перенос по словам
                    wrapMode: Text.WordWrap
                    padding: 16
                }
            } //errorDialog

            //модель с сообщениями
            //записи добавляются из кода при приходе сигнала messageReceived
            ListModel {
                  id: messagesModel
              }

            //отображение содержимого модели в виде списка
            ListView {
                id: messageList

                //модель которую представляет
                model: messagesModel

                //размеры списка
                width: parent.width - 30
                height: 200
                clip: true


                //верх привязать к низу верхнего блока
                anchors.top: topBar.bottom
                //низ привязать в верху нижнего блока
                anchors.bottom: inputBar.top
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 15

                onCountChanged: {
                    //отложенный вызов скроллинга, чтобы дождаться отрисовки нового элемента
                    Qt.callLater(messageList.positionViewAtEnd)
                    }

                // в делегате определяется способ отображения элемента
                delegate: Item{
                    //размеры делегата
                    width: messageList.width
                    //высота отпределена относительно высоты текста
                    implicitHeight: textItem.implicitHeight + 16
                    //
                    Rectangle {
                        id: bubble
                        radius: 8

                        //цвет в зависимости от признака в модели "свой/чужой"
                        color: model.isOwn ? "#2B649E" : "#212F3D"
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.margins: 4

                        //выравнивание "пузыря", свои справа, чужие слева
                        anchors.left: model.isOwn ? undefined : parent.left
                        anchors.right: model.isOwn ? parent.right : undefined

                        //максимальная ширина "пузыря"
                        //textItem.implicitWidth — "естественная" ширина текста внутри Text: сколько места нужно, чтобы отрисовать строку
                        width: Math.min(parent.width * 0.8, textItem.implicitWidth + 16)
                        height: textItem.implicitHeight + 8
                    } //bubble

                    //компонент для отображения текста сообщений внутри "пузыря"
                    Text {
                        id: textItem
                        //непосредственно отображается сообщение без ника
                        text: model.displayText
                        color: "white"
                        wrapMode: Text.WordWrap

                        //текст заполняет весь "пузырь"
                        anchors.fill: parent
                        anchors.leftMargin:  model.isOwn ? 8  : 12
                        anchors.rightMargin: model.isOwn ? 12 : 8

                        //горизонтальное выравнивание текста "своего/чужого" сообщения
                        horizontalAlignment: model.isOwn ? Text.AlignRight : Text.AlignLeft
                        verticalAlignment: Text.AlignVCenter
                    } //textItem
                }
            } //messageList

            Row{
                id: inputBar

                spacing: 8

                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.margins: 15

                TextField
                {
                  id: messageInput
                  placeholderText: "Сообщение..."
                  placeholderTextColor: "#8E9DAA"
                  width: inputBar.width - sendBtn.implicitWidth - inputBar.spacing - 30
                  color: "white"

                  //отправка сообщения по нажатию Enter
                  onAccepted: sendMessageIfNotEmpty()

                  //фон для поля ввода
                  background: Rectangle{
                      radius: 8
                      color: "#1F2A38"
                      border.color: "#2F3A48"
                  }
                } //messageInput

                Button
                {
                    id: sendBtn
                    text: "Отправить"
                    onClicked: sendMessageIfNotEmpty()
                    background: Rectangle{
                        radius: 8
                        //цвет кнопки при нажатии и отпускании
                        color: sendBtn.down ? "#d0d0d0" : "#e0e0e0"
                    }
                } //sendBtn
            }


        //связь сигнала С++ и одноименного слота QML при отправке сообщения
        //В C++ испускается сигнал messageReceived(text), добавляем строку в модель
        Connections
        {
            target: chatClient
            function onMessageReceived(text){
                //получаем ник
                //поиск позиции двоеточия в тексте
                var sep = text.indexOf(":")
                //сохраняем имя/ник
                var author = sep > 0 ? text.substring(0,sep) : ""
                //сравнение автора сообщения с текущим ником клиента из C++
                //если равны, то сообение "своё", иначе "чужое"
                var is_own  = (author === chatClient.nickName)

                //сообщение для отображения(без ника)
                var display_text = sep > 0 ? text.substring(sep + 1).trim() : text

                //добавляем в модель признаки
                messagesModel.append({
                    "msg" : text,
                    "displayText" : display_text,
                    "isOwn" : is_own})
            }

        }

        //реакция на сигнал возникновения ошибки
        Connections
        {
            target: chatClient

            function onErrorOccurred(text)
            {
                errorDialog.open()
            }
        }
}
