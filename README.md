# Desktop Snow

A small program that makes snow on your desktop. I made it because I wanted some winter on my PC :)

Snow falls, stays on top of your windows and you can shake it off with the mouse.
If you move a window, the snow falls down from it.
When you open a game or any app in full screen, it stops, so it does not eat your PC.

Windows 10 and 11.

## Download

Get [SnowSetup.exe](https://github.com/VoxelKat/DesktopSnow/releases/latest/download/SnowSetup.exe) and run it. That's all.

Windows may say it is not safe, because I don't have a digital signature.
Press "More info" and "Run anyway". The code is all here if you want to check it.

Right click the snowflake near the clock and open Settings. You can change snow amount, speed, size, wind and more.
There is also "Check for updates".

Snow also lies on desktop icons and taskbar icons.
Hold Ctrl + Alt and the left mouse button to make a snowball, then release to throw it.
If you don't want snow on some program, add it to the list in Settings. Its window gets a hot wire.

## Your language

Go to `%LOCALAPPDATA%\Programs\DesktopSnow\lang`, copy `en.txt`, rename it (for example `fr.txt`) and translate it.
Then choose it in the menu.

If you change a language that comes with the program, save it with another name, or the next update will overwrite it.

## If you want to build it yourself

Install Visual Studio 2022 with C++ and run `build.bat`.
You can play with numbers in `config.h` (speed, amount of snow and so on).

Found a bug or have an idea? Open an issue.

MIT license, do what you want with it.
