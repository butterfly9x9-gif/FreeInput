# Lua 5.4.8

Source from the [official Lua distribution](https://www.lua.org/ftp/), archive `lua-5.4.8.tar.gz`.
SHA-256 `4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae`.

FreeInput builds the language core, auxiliary library and math library from the upstream src directory. The command line tools, module loader, library initializer and other standard library modules are omitted. The host opens only math and removes both random functions. Filter API 1 accepts text chunks only.

See [the upstream license](LICENSE.txt) and [the filter adapter](../../src/app/filters/lua.cpp).
