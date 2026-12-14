# NovaPS1

Экспериментальный эмулятор PlayStation 1 с собственным ядром на C++ и
лаунчером для Windows.
<img width="1912" height="967" alt="image" src="https://github.com/user-attachments/assets/4e34c457-3ef7-43e7-b172-f95199ea03c7" />


> **Проект находится в разработке.** Совместимость и скорость игр не
> гарантируются; звук пока не выводится. Некоторые игры могут работать
> неправильно или не запускаться.

## Скриншоты

Лаунчер и библиотека. Названия игр на скриншоте — демонстрационные записи.

![Библиотека лаунчера NovaPS1 с демонстрационными играми](<img width="1675" height="993" alt="image" src="https://github.com/user-attachments/assets/516a363f-bc08-4e80-99c2-eebc95b2ab92" />
)

Настройки BIOS и клавиш:

![Окно настроек BIOS и управления NovaPS1](<img width="752" height="880" alt="image" src="https://github.com/user-attachments/assets/2f69d141-1544-4422-b919-a28b1cb359d4" />
)

## Быстрый запуск на Windows

1. Запустите `NovaLauncher.exe` из корня проекта.
2. Откройте **BIOS и настройки** и выберите свой BIOS размером 512 КБ.
   Если локальный файл `NovaPS1\Launcher\bios\SCPH1001.BIN` существует,
   он используется по умолчанию.
3. Нажмите **Добавить игру** или **Импорт папки**, выберите образ и запустите
   игру кнопкой **Запустить (тест)**.

Используйте только законно полученные BIOS и игры. BIOS и образы игр не
должны публиковаться вместе с проектом.

Лаунчер запускает собственное ядро
`NovaPS1\build\bin\nova-ps1.exe`; этот файл должен находиться на своём месте.
Кнопка **RU / EN** переключает язык интерфейса. Библиотека, язык, путь к BIOS
и назначения клавиш сохраняются в `%LOCALAPPDATA%\NovaPS1\library.json`.
Сами файлы игр и обложек не копируются и не удаляются при удалении из библиотеки.

Импорт папки вручную просматривает также подпапки и добавляет CUE, отдельные
BIN и PS-X EXE. BIN, упомянутый в CUE, отдельно не добавляется. Ядро
экспериментально поддерживает raw BIN с секторами 2352 байта и CUE с одним
файлом и первой дорожкой MODE2/2352. ISO и многосоставные CUE не поддерживаются.
Обычные Windows EXE не являются играми PS-X EXE.

## Управление

В **BIOS и настройки** нажмите кнопку напротив нужного действия, затем клавишу
и **Сохранить клавиши**. Изменения применятся при следующем запуске игры.
Кнопка **Сбросить** возвращает стандартную раскладку в редакторе; для её
сохранения также нажмите **Сохранить клавиши**.

| Клавиши по умолчанию | Кнопки PS1 |
|---|---|
| Стрелки | D-pad |
| X / C / V / T | Cross / Circle / Square / Triangle |
| Q / W / A / S | L1 / R1 / L2 / R2 |
| Enter / Shift | Start / Select |
| L / N | L3 / R3 |

F8 включает и выключает цифровое руление мышью; левая и правая кнопки мыши
соответствуют Cross и Circle. Escape освобождает мышь или закрывает окно игры.
Это цифровой контроллер, а не эмуляция мыши PlayStation.

## Сборка и тесты

Для ядра нужны CMake 3.20+ и компилятор с поддержкой C++20:

```powershell
cmake -S NovaPS1 -B NovaPS1/build -DCMAKE_BUILD_TYPE=Release
cmake --build NovaPS1/build --config Release
ctest --test-dir NovaPS1/build -C Release --output-on-failure
```

Для сборки и тестирования Windows-лаунчера нужен компилятор .NET Framework:

```powershell
.\NovaPS1\Launcher\build.cmd -test
```

Результат сборки лаунчера — `NovaLauncher.exe` в корне проекта.

## Текущее состояние

Ядро содержит интерпретатор MIPS, GTE, программный GPU, CD-ROM, DMA, таймеры,
SPU и цифровой контроллер. Реализация подсистем и таймингов неполная; окно
видео и запуск игр экспериментальны. В одном автоматическом тесте A2 Racer III
были видны трасса и автомобиль, но это не подтверждает полную совместимость
или играбельную частоту кадров.

## English

NovaPS1 is an experimental PS1 emulator with a C++ core and a Windows launcher.
Use **RU / EN** to switch languages, supply your own legally obtained 512 KiB
BIOS and game images, then add a game or import a folder. Audio output and full
game compatibility are not implemented. See the build and controls sections
above; the screenshots use fictional library entries.

