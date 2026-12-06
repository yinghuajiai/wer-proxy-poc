add_rules("mode.release", "mode.debug")

target("WERHandler")
    set_kind("shared")
    set_filename("WERHandler.dll")
    add_files("src/werhandler_proxy.cpp")
    set_languages("c++20")
    add_cxflags("/utf-8", "/EHa")
    -- 导出用 __declspec(dllexport) 声明，不需要 .def 文件。
    -- 注意不能 strip：导出表必须保留。
    add_shflags("/NOENTRY")
