# qMMANA

qMMANA — Qt версия MMANA, основанная на [MMANA 1.77](https://github.com/ja7ude/MMANA).
Программа предназначена для моделирования и расчёта антенн.

Благодарим Макото Мори (Makoto Mori, **JE3HHT**) за создание оригинальной MMANA.

## Сборка и запуск

Для сборки нужны компилятор C++20, CMake 3.24 или новее, Ninja и Qt 6.2 или новее
с модулями Widgets и PrintSupport. Выполняйте команды из корня репозитория.

### Windows x64

Установите Visual Studio с компонентами для разработки классических приложений
на C++ и комплект Qt для MSVC x64. Откройте `cmd.exe` и укажите в `QT_ROOT`
путь к каталогу комплекта Qt, в котором находятся папки `bin` и `lib`.

```bat
set "QT_ROOT=C:\Qt\6.8.3\msvc2022_64"
set "Qt6_DIR=%QT_ROOT%\lib\cmake\Qt6"
build_gui.bat gui-release
set "PATH=%QT_ROOT%\bin;%PATH%"
build\gui-release\bin\qmmana.exe
```

### Ubuntu 24.04

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev
cd src
cmake --preset gui-release
cmake --build --preset gui-release --target qmmana_gui
../build/gui-release/bin/qmmana_gui
```

Подробности и другие варианты сборки — в [BUILDING.txt](src/BUILDING.txt).

## Обратная связь

По вопросам и предложениям о qMMANA пишите на [eu1afy.mail@gmail.com](mailto:eu1afy.mail@gmail.com).

73! EU1AFY