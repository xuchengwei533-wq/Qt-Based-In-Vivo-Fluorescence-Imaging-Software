#include "zmotion_native.h"
#include <QCoreApplication>
#include <stdexcept>
#include <type_traits>

ZMotionNative::ZMotionNative()
    : library_(QCoreApplication::applicationDirPath() + "/zauxdll.dll")
{
    if (!library_.load())
        throw std::runtime_error(library_.errorString().toStdString());
    auto bind = [this](auto &target, const char *name, bool required = true) {
        target = reinterpret_cast<std::decay_t<decltype(target)>>(library_.resolve(name));
        if (required && !target)
            throw std::runtime_error(QString("控制卡 DLL 缺少接口 %1").arg(name).toStdString());
    };
    bind(SearchEthlist, "ZAux_SearchEthlist");
    bind(OpenEth, "ZAux_OpenEth");
    bind(Close, "ZAux_Close");
    bind(SetAtype, "ZAux_Direct_SetAtype");
    bind(GetAtype, "ZAux_Direct_GetAtype");
    bind(SetUnits, "ZAux_Direct_SetUnits");
    bind(GetUnits, "ZAux_Direct_GetUnits");
    bind(Connect, "ZAux_Direct_Connect");
    bind(Single_Cancel, "ZAux_Direct_Single_Cancel");
    bind(Rapidstop, "ZAux_Direct_Rapidstop");
    bind(SetInvertIn, "ZAux_Direct_SetInvertIn");
    bind(GetInvertIn, "ZAux_Direct_GetInvertIn");
    bind(GetIn, "ZAux_Direct_GetIn");
    bind(SetOp, "ZAux_Direct_SetOp");
    bind(GetOp, "ZAux_Direct_GetOp");
    bind(GetMpos, "ZAux_Direct_GetMpos");
    bind(GetDpos, "ZAux_Direct_GetDpos");
    bind(SetMpos, "ZAux_Direct_SetMpos");
    bind(GetIfIdle, "ZAux_Direct_GetIfIdle");
    bind(GetAxisStatus, "ZAux_Direct_GetAxisStatus");
    bind(SetAxisStatus, "ZAux_Direct_SetAxisStatus", false);
    bind(SetAxisEnable, "ZAux_Direct_SetAxisEnable");
    bind(GetAxisEnable, "ZAux_Direct_GetAxisEnable");
    bind(SetSpeed, "ZAux_Direct_SetSpeed");
    bind(SetAccel, "ZAux_Direct_SetAccel");
    bind(SetDecel, "ZAux_Direct_SetDecel");
    bind(SetLspeed, "ZAux_Direct_SetLspeed");
    bind(SetSramp, "ZAux_Direct_SetSramp");
    bind(Single_Vmove, "ZAux_Direct_Single_Vmove");
    bind(GetVpSpeed, "ZAux_Direct_GetVpSpeed");
    bind(SetCreep, "ZAux_Direct_SetCreep");
    bind(SetDatumIn, "ZAux_Direct_SetDatumIn");
    bind(Single_Move, "ZAux_Direct_Single_Move");
    bind(Single_MoveAbs, "ZAux_Direct_Single_MoveAbs");
    bind(Single_Datum, "ZAux_Direct_Single_Datum");
    bind(GetHomeStatus, "ZAux_Direct_GetHomeStatus");
}
