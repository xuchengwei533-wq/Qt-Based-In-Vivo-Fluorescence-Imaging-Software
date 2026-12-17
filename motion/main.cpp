#include "main_form.h"
#include <QApplication>
#include <QFont>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setFont(QFont("Microsoft YaHei UI", 9));
    MainForm window;
    window.show();
    return app.exec();
}
