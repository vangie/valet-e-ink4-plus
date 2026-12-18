#pragma once

// main 组件统一用 -fno-exceptions 编译（见 main/CMakeLists.txt）：上游 2.0.93 的异常
// 展开表和类型信息让 5 MiB OTA 槽放不下。上游头文件里用异常表达错误的地方走这里：
// 保留异常的源文件（VALET_EXCEPTION_OK_SOURCES）照旧 throw，其余直接中止。
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
#define VALET_HAS_EXCEPTIONS 1
#else
#define VALET_HAS_EXCEPTIONS 0
#endif

#if VALET_HAS_EXCEPTIONS
#define VALET_THROW(...) throw __VA_ARGS__
#else
#define VALET_THROW(...) __builtin_trap()
#endif
