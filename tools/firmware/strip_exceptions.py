#!/usr/bin/env python3
"""生成去掉 C++ 异常语法的源码副本（配置阶段由 main/CMakeLists.txt 调用）。

上游 2.0.93 用 try/catch 从内存不足中恢复。main 组件统一 -fno-exceptions 后，
这些展开表和类型信息不再进镜像，5 MiB OTA 槽才放得下。含 try/catch/throw 的
源文件在这里生成副本：try 保留为普通块，catch 丢弃，throw 换成 __builtin_trap()。
仓库里的上游源码保持原样，方便后续合并。输出写到标准输出的相对路径即被改写的文件。
"""
import argparse
import os
import re
import sys

EXCEPTION_RE = re.compile(r'\btry\s*\{|\)\s*try\s*\{|\bcatch\s*\(|\bthrow\b')


def skip_literal(src, i):
    """跳过注释、字符串、字符和原始字符串字面量，返回结束位置或 None。"""
    n = len(src)
    c = src[i]
    if c == '"' or c == "'":
        quote = c
        i += 1
        while i < n:
            if src[i] == '\\':
                i += 2
                continue
            if src[i] == quote:
                return i + 1
            if src[i] == '\n':
                return i
            i += 1
        return i
    if src.startswith('//', i):
        j = src.find('\n', i)
        return n if j < 0 else j
    if src.startswith('/*', i):
        j = src.find('*/', i + 2)
        return n if j < 0 else j + 2
    if c == 'R' and src.startswith('R"', i) and (i == 0 or not (src[i - 1].isalnum() or src[i - 1] == '_')):
        m = re.match(r'R"([^(]*)\(', src[i:])
        if m:
            end = src.find(')' + m.group(1) + '"', i)
            return n if end < 0 else end + len(m.group(1)) + 2
    return None


def skip_ws(src, i):
    n = len(src)
    while i < n:
        if src[i].isspace():
            i += 1
            continue
        lit = skip_literal(src, i)
        if lit is not None:
            i = lit
            continue
        break
    return i


def match_brace(src, i):
    """src[i] == '{'，返回配对 '}' 的下标。"""
    depth = 0
    n = len(src)
    j = i
    while j < n:
        lit = skip_literal(src, j)
        if lit is not None:
            j = lit
            continue
        if src[j] == '{':
            depth += 1
        elif src[j] == '}':
            depth -= 1
            if depth == 0:
                return j
        j += 1
    raise ValueError('unmatched brace')


def match_paren(src, i):
    """src[i] == '('，返回配对 ')' 之后的下标。"""
    depth = 0
    n = len(src)
    j = i
    while j < n:
        lit = skip_literal(src, j)
        if lit is not None:
            j = lit
            continue
        if src[j] == '(':
            depth += 1
        elif src[j] == ')':
            depth -= 1
            if depth == 0:
                return j + 1
        j += 1
    raise ValueError('unmatched paren')


def strip(src):
    out = []
    i = 0
    n = len(src)
    while i < n:
        lit = skip_literal(src, i)
        if lit is not None:
            out.append(src[i:lit])
            i = lit
            continue
        m = re.match(r'[A-Za-z_]\w*', src[i:])
        if m:
            word = m.group(0)
            j = i + len(word)
            if word == 'try':
                k = skip_ws(src, j)
                if k < n and src[k] == '{':
                    # 去掉 try 关键字，块保留为普通作用域；catch 子句整体丢弃。
                    i = j
                    continue
            if word == 'catch':
                k = skip_ws(src, j)
                if k < n and src[k] == '(':
                    k = skip_ws(src, match_paren(src, k))
                if k < n and src[k] == '{':
                    i = match_brace(src, k) + 1
                    continue
            if word == 'throw':
                k = skip_ws(src, j)
                if k < n and src[k] == ';':
                    out.append('do {} while (0);')
                    i = k + 1
                    continue
                p = j
                depth = 0
                while p < n:
                    lit = skip_literal(src, p)
                    if lit is not None:
                        p = lit
                        continue
                    if src[p] in '({[':
                        depth += 1
                    elif src[p] in ')}]':
                        depth -= 1
                    elif src[p] == ';' and depth == 0:
                        break
                    p += 1
                out.append('__builtin_trap();')
                i = p + 1
                continue
            out.append(word)
            i = j
            continue
        out.append(src[i])
        i += 1
    return ''.join(out)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source-root', required=True)
    parser.add_argument('--output-root', required=True)
    parser.add_argument('sources', nargs='*')
    args = parser.parse_args()

    source_root = os.path.abspath(args.source_root)
    output_root = os.path.abspath(args.output_root)
    # 生成副本放在镜像目录里；同目录引号头文件（#include "x.h"）要先在原目录找，所以
    # 把源码头文件以符号链接放到镜像目录的相同相对位置，编译时不用改 -I 顺序。
    # 必须用链接而不是拷贝：同一头文件会分别从原目录和镜像目录被包含，#pragma once
    # 按文件身份去重，拷贝出来会被当成两个文件（重复定义）。
    for root, dirs, files in os.walk(source_root):
        dirs[:] = [d for d in dirs if d not in ('noexc', 'build')]
        for name in files:
            if not name.endswith(('.h', '.hpp', '.hh', '.hxx', '.inc', '.inl', '.ipp', '.tpp')):
                continue
            src_path = os.path.join(root, name)
            rel = os.path.relpath(src_path, source_root)
            dst_path = os.path.join(output_root, rel)
            os.makedirs(os.path.dirname(dst_path), exist_ok=True)
            if os.path.islink(dst_path) and os.readlink(dst_path) == src_path:
                continue
            if os.path.lexists(dst_path):
                os.remove(dst_path)
            os.symlink(src_path, dst_path)
    rewritten = []
    for rel in args.sources:
        path = os.path.join(source_root, rel)
        with open(path, encoding='utf-8') as f:
            src = f.read()
        if not EXCEPTION_RE.search(src):
            continue
        stripped = strip(src)
        dst = os.path.join(output_root, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if os.path.exists(dst):
            with open(dst, encoding='utf-8') as f:
                if f.read() == stripped:
                    rewritten.append(rel)
                    continue
        with open(dst, 'w', encoding='utf-8') as f:
            f.write(stripped)
        rewritten.append(rel)
    for rel in rewritten:
        print(rel)


if __name__ == '__main__':
    sys.exit(main())
