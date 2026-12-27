# Desktop Snow

A small program that makes snow on your desktop. I made it because I wanted some winter on my PC :)

Snow falls, stays on top of your windows and you can shake it off with the mouse.
If you move a window, the snow falls down from it.
When you open a game or any app in full screen, it stops, so it does not eat your PC.

Windows 10 and 11.

## Download

Get [SnowSetup.exe](https://github.com/VoxelKat/DesktopSnow/releases/latest/download/SnowSetup.exe) and run it. It asks where to install and which shortcuts you want. That's all.

Windows may say it is not safe, because I don't have a digital signature.
Press "More info" and "Run anyway". The code is all here if you want to check it.

Right click the snowflake near the clock and open Settings. Language and your own translations are there too. You can change snow amount, speed, size, wind and more.
There is also "Check for updates".

Snow also lies on desktop icons.
Press Ctrl + Alt + S to turn the snow off or on (you can change the keys in Settings).
You can also install a version from a file (the small folder button next to "Check for updates").

Hold the mouse wheel button and move over the snow to roll a snowball. Grab it with the left button to throw it.
You can pick any snow color or turn on rainbow snow. Light and dark theme are there too.
Watch a movie in full screen for a while and maybe someone will wait for you on the taskbar.
And come at midnight on New Year :)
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
