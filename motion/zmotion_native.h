#pragma once
#include <qt_windows.h>
#include <QLibrary>

// Windows SDK ABI used by the supplied 64-bit zauxdll.dll.
class ZMotionNative final {
public:
    ZMotionNative();
    int (WINAPI *SearchEthlist)(char *, unsigned, unsigned) = nullptr;
    int (WINAPI *OpenEth)(char *, void **) = nullptr;
    int (WINAPI *Close)(void *) = nullptr;
    int (WINAPI *SetAtype)(void *, int, int) = nullptr;
    int (WINAPI *GetAtype)(void *, int, int *) = nullptr;
    int (WINAPI *SetUnits)(void *, int, float) = nullptr;
    int (WINAPI *GetUnits)(void *, int, float *) = nullptr;
    int (WINAPI *Connect)(void *, float, int, int) = nullptr;
    int (WINAPI *Single_Cancel)(void *, int, int) = nullptr;
    int (WINAPI *Rapidstop)(void *, int) = nullptr;
    int (WINAPI *SetInvertIn)(void *, int, int) = nullptr;
    int (WINAPI *GetInvertIn)(void *, int, int *) = nullptr;
    int (WINAPI *GetIn)(void *, int, unsigned *) = nullptr;
    int (WINAPI *SetOp)(void *, int, unsigned) = nullptr;
    int (WINAPI *GetOp)(void *, int, unsigned *) = nullptr;
    int (WINAPI *GetMpos)(void *, int, float *) = nullptr;
    int (WINAPI *GetDpos)(void *, int, float *) = nullptr;
    int (WINAPI *SetMpos)(void *, int, float) = nullptr;
    int (WINAPI *GetIfIdle)(void *, int, int *) = nullptr;
    int (WINAPI *GetAxisStatus)(void *, int, int *) = nullptr;
    int (WINAPI *SetAxisStatus)(void *, int, int) = nullptr;
    int (WINAPI *SetAxisEnable)(void *, int, int) = nullptr;
    int (WINAPI *GetAxisEnable)(void *, int, int *) = nullptr;
    int (WINAPI *SetSpeed)(void *, int, float) = nullptr;
    int (WINAPI *SetAccel)(void *, int, float) = nullptr;
    int (WINAPI *SetDecel)(void *, int, float) = nullptr;
    int (WINAPI *SetLspeed)(void *, int, float) = nullptr;
    int (WINAPI *SetSramp)(void *, int, float) = nullptr;
    int (WINAPI *Single_Vmove)(void *, int, int) = nullptr;
    int (WINAPI *GetVpSpeed)(void *, int, float *) = nullptr;
    int (WINAPI *SetCreep)(void *, int, float) = nullptr;
    int (WINAPI *SetDatumIn)(void *, int, int) = nullptr;
    int (WINAPI *Single_Move)(void *, int, float) = nullptr;
    int (WINAPI *Single_MoveAbs)(void *, int, float) = nullptr;
    int (WINAPI *Single_Datum)(void *, int, int) = nullptr;
    int (WINAPI *GetHomeStatus)(void *, int, unsigned *) = nullptr;
private:
    QLibrary library_;
};
