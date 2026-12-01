#include "pyeastwood.h"
#include "eastwood/StdDef.h"
#include "eastwood/ShpFile.h"
#include "eastwood/Surface.h"

#include "pyaudfile.h"
#include "pycpsfile.h"
#include "pyemcfile.h"
#include "pyfntfile.h"
#include "pyicnfile.h"
#include "pyinifile.h"
#include "pyisofile.h"
#include "pymapfile.h"
#include "pypakfile.h"
#include "pypalfile.h"
#include "pypcxfile.h"
#include "pypalette.h"
#include "pyshpfile.h"
#include "pysound.h"
#include "pystringfile.h"
#include "pysurface.h"
#include "pytmpfile.h"
#include "pyvocfile.h"
#include "pyvqpfile.h"
#include "pywsafile.h"
#include "pyxmifile.h"

using namespace eastwood;

static const char __author__[] =
"The eastwood python module was written by:\n\
\n\
    Per Øyvind Karlsen <proyvind@moondrake.org>\n\
";

static PyModuleDef moduledef = {
    PyModuleDef_HEAD_INIT,
    "pyeastwood",
    nullptr,
    -1,
    nullptr
};

PyMODINIT_FUNC
PyInit_pyeastwood()
{
    PyObject *module = PyModule_Create(&moduledef);
    if (!module)
        return nullptr;

    PyTypeObject *types[] = {
        &AudFile_Type, &CpsFile_Type, &EmcFile_Type, &FntFile_Type, &IcnFile_Type,
        &IniFile_Type, &InstallShieldFile_Type, &IsoFile_Type, &MapFile_Type,
        &PakFile_Type, &Palette_Type, &PalFile_Type, &PcxFile_Type, &ShpFile_Type,
        &Sound_Type, &StringFile_Type, &Surface_Type, &TmpFile_Type, &VocFile_Type,
        &VqpFile_Type, &WsaFile_Type, &XmiFile_Type
    };
    for (auto *type : types) {
        if (PyModule_AddType(module, type) < 0) {
            Py_DECREF(module);
            return nullptr;
        }
    }

    if (PyModule_AddStringConstant(module, "__author__", __author__) < 0 ||
        PyModule_AddStringConstant(module, "__version__", VERSION) < 0) {
        Py_DECREF(module);
        return nullptr;
    }

    const struct { const char *name; long value; } constants[] = {
        {"Scale2X", Scale2X},
        {"Scale2X3", Scale2X3},
        {"Scale2X4", Scale2X4},
        {"Scale3X", Scale3X},
        {"Scale4X", Scale4X},
        {"Mmpx2X", Mmpx2X},
        {"SuperXbr2X", SuperXbr2X},
        {"Hq4X", Hq4X},
        {"TILE_NORMAL", TILE_NORMAL},
        {"TILE_FLIPH", TILE_FLIPH},
        {"TILE_FLIPV", TILE_FLIPV},
        {"TILE_ROTATE", TILE_ROTATE},
        {"MISSION_DESCRIPTION", MISSION_DESCRIPTION},
        {"MISSION_WIN", MISSION_WIN},
        {"MISSION_LOSE", MISSION_LOSE},
        {"MISSION_ADVICE", MISSION_ADVICE},
        {"I_SINC_BEST_QUALITY", I_SINC_BEST_QUALITY},
        {"I_SINC_MEDIUM_QUALITY", I_SINC_MEDIUM_QUALITY},
        {"I_SINC_FASTEST", I_SINC_FASTEST},
        {"I_ZERO_ORDER_HOLD", I_ZERO_ORDER_HOLD},
        {"I_LINEAR", I_LINEAR},
        {"FMT_U8", FMT_U8},
        {"FMT_S8", FMT_S8},
        {"FMT_U16LE", FMT_U16LE},
        {"FMT_S16LE", FMT_S16LE},
        {"FMT_U16BE", FMT_U16BE},
        {"FMT_S16BE", FMT_S16BE},
    };
    for (const auto &constant : constants) {
        if (PyModule_AddIntConstant(module, constant.name, constant.value) < 0) {
            Py_DECREF(module);
            return nullptr;
        }
    }
    return module;
}
