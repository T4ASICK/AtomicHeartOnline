# Atomic Heart Ghost Co-op

Текущий релиз / Current release: **0.12.1**.

[![Спонсировать / Donate · Boosty](assets/sponsor-ru.svg)](https://boosty.to/tchasick/donate)

![Напарник двигается рядом с игроком в Atomic Heart](assets/gameplay/coop-movement.gif)

![Модель напарника крупным планом в Atomic Heart](assets/gameplay/coop-closeup.gif)

![Движение по локации с напарником в Atomic Heart](assets/gameplay/coop-exploration.gif)

![Напарник рядом с раненым игроком в Atomic Heart](assets/gameplay/coop-wounded.gif)

![Напарник с оружием подбегает и разворачивается в помещении в Atomic Heart](assets/gameplay/coop-indoor-movement.gif)

![Напарник в облике Рафика в Atomic Heart](assets/gameplay/coop-rafik.gif)

[Русский](#ru) | [English](#en)

<a id="ru"></a>

## Русский

Визуальный кооп для **до 8 игроков, включая хоста**, по LAN.
Персонажи напарников, движения, оружие и анимации отображаются в вашей игре.
Враги, задания, урон, предметы и сохранения остаются отдельными.

Оружие основной игры и DLC 1–4 отображается у напарников, включая варианты
Лимбо, «Кузьмич», «Громовержец» и модели «Клуши»/«Секатора» из DLC‑4.
Для новых вариантов оружия всем участникам нужна версия мода 0.12.1 или новее.

### Требования и установка

- Windows x64 и Atomic Heart; одинаковая версия игры и мода у всех участников.
- Отдельно установленный [UE4SS for Atomic Heart](https://www.nexusmods.com/atomicheart/mods/186):
  `3.0.1 Beta #0 / cce0ed64`. SHA-256 файла `UE4SS.dll`:
  `A10A74378D90588FADE051AF00D0D4A76AAF87969DB262110031E2DEF05BA336`.
- Для подключения нужны IPv4-адрес хоста, общий код комнаты и доступ к UDP 47777.

1. Установите UE4SS отдельно в `AtomicHeart/Binaries/Win64`. Нужны его DLL,
   загрузчик, конфигурация, `MemberVariableLayout.ini` и `UE4SS_Signatures`.
2. Скачайте **установочный ZIP из Releases**, распакуйте в отдельную папку.
   GitHub **Code → Download ZIP** содержит исходники, а не готовый мод.
3. При закрытой игре запустите `Install.cmd` из архива. Пример другого пути:

```powershell
.\Install.cmd -GamePath "D:\Games\Atomic Heart"
```

Установщик копирует DLL и PAK, включает обе записи мода и настраивает UE4SS.

Для удаления запускайте `Install.cmd -Uninstall` с тем же `-GamePath`.
Архив `*-symbols.zip` содержит необязательные PDB/MAP и не нужен игрокам.

### Меню мода

> Открывается по клавише Home

- Хост выбирает **Сессия → Создать**, задаёт код комнаты и нажимает
  **Создать LAN-сервер**. Сервер работает внутри игры хоста, пока она открыта.
- Остальные выбирают **Сессия → Подключиться** и вводят IPv4-адрес хоста и
  тот же код комнаты.
- **Игроки**: до семи напарников; кнопка телепортации справа напротив каждого имени.
  Для другой карты и устаревших координат кнопка недоступна.
- **Кастомизация**: ник 1–24 символа, кнопка сохранения, выбор облика.
- **Покинуть сессию** отключает соединение.

Статус отдельно показывает число участников и число передаваемых персонажей.
Загрузите сохранение на одной карте.

![Меню сессии](assets/ui/lan-session.png)
![Игроки и телепортация](assets/ui/teleport-players.png)

### Ручная установка

| Из архива | В игре |
| --- | --- |
| `mod/AHGhostCoop` | `AtomicHeart/Binaries/Win64/Mods/AHGhostCoop` |
| `dist/AHGhostCoopNative.dll` | `AtomicHeart/Binaries/Win64/Mods/AHGhostCoopNative/dlls/main.dll` |
| `dist/AHGhostCoopNavigation_P.pak` | `AtomicHeart/Content/Paks/~mods/AHGhostCoopNavigation_P.pak` |

В `Mods/mods.txt` включите `AHGhostCoop : 1` и `AHGhostCoopNative : 1`.
В существующих разделах `UE4SS-settings.ini` установите:

```ini
[Hooks]
HookEngineTick=1
HookGameViewportClientTick=1
[General]
EnableHotReloadSystem=0
[Debug]
ConsoleEnabled=0
GuiConsoleEnabled=0
```

<a id="en"></a>

## English

Visual co-op for **up to eight players including the host**, over LAN.
Peer models, movement, weapons and animations are visible; enemies, damage,
quests, items and saves remain independent.

Peer weapons include the base game and DLC 1–4, including Limbo variants,
Kuzmich, Gromoverzhec and the DLC4 Klusha/Secateur models. All peers need
mod version 0.12.1 or newer for these weapon IDs.

UE4SS must be installed separately; the supported Atomic Heart build and
SHA-256 are listed above.

Extract the player release ZIP, close the game and run `Install.cmd`. Use
`-GamePath "D:\Games\Atomic Heart"` for a custom location.
`Code → Download ZIP` is source code, and `*-symbols.zip` is optional debugging data.

### Mod menu

> Opens with the Home key

Load a save and open Session. The host selects Create and sets a room code.
Other players select Join and enter the host’s IPv4 address and the same room
code. The session uses UDP 47777. Players lists peers with a teleport button on
each row. Customization contains a nickname field (1–24 characters), a save
button and appearance selection. Leave session disconnects you.
All peers need the same game/mod version and map.

### Manual installation

| From the archive | In the game |
| --- | --- |
| `mod/AHGhostCoop` | `AtomicHeart/Binaries/Win64/Mods/AHGhostCoop` |
| `dist/AHGhostCoopNative.dll` | `AtomicHeart/Binaries/Win64/Mods/AHGhostCoopNative/dlls/main.dll` |
| `dist/AHGhostCoopNavigation_P.pak` | `AtomicHeart/Content/Paks/~mods/AHGhostCoopNavigation_P.pak` |

Enable `AHGhostCoop : 1` and `AHGhostCoopNative : 1` in `Mods/mods.txt`.
Apply the `UE4SS-settings.ini` values shown in the [manual installation instructions above](#ручная-установка).

Code license: [MIT](LICENSE). Dependencies and game-data provenance:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
