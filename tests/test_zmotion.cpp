#include "motion/zmotion_native.h"
#include <QCoreApplication>
#include <QDebug>

int main(int argc, char **argv)
{
    QCoreApplication application(argc,argv);
    try {
        // Resolve exports only. Do not search the network or connect to a controller.
        ZMotionNative library;
        if (!library.OpenEth || !library.Close || !library.Rapidstop) return 2;
    } catch (const std::exception &e) {
        qCritical().noquote() << QString::fromUtf8(e.what());
        return 1;
    }
    return 0;
}
