# Handoff: продолжение работы над Traceless-VPN

Прочитай этот файл целиком в начале сессии и продолжи с раздела «Текущие задачи».

## Состояние проекта (уже сделано, не переделывать)

- Форк AmneziaVPN «Traceless-VPN», версия 5.1.1.14. Протокол TP3 (профиль поверх AWG 3.1, amneziawg-go 3.1.20261116): цепочка I1–I5 и junk-train собираются заново на каждое подключение, старый фиксированный QUIC-шаблон больше не отправляется. RandomTrailers, content padding 0-8, per-client PSK, быстрые таймеры, MTU с учётом паддинга. Очистка legacy VPN-контейнеров перед установкой, миграция TP1/TP2→TP3 (upgrade_tp3.sh идемпотентный). README/README_RU обновлены. Сервер для этой правки переустанавливать не нужно.
- Toolchain на машине пользователя УЖЕ установлен и работает: Python 3.12, CMake 4.4.4, Ninja, Conan 2.28, Qt 6.10.1, QtIFW 4.7, VS2026. Кэш conan прогрет. Сборка: `deploy\build.bat -i ifw` из корня репо (инкрементальная ~5-10 мин, полная дольше). PATH для сборки см. в истории или build.bat.
- Установщик `deploy\build\Traceless_5.1.1.13_windows_x64.exe` (81.9 МБ) собран с фиксами:
  - `deploy/installer/qif/componentscript.js`: служба регистрируется через `sc create Traceless-service binpath= ... start= auto depend= BFE/nsi` (upstream-подход), убраны вызовы несуществующего Traceless-Service-Remove.exe.
  - `deploy/data/windows/post_uninstall.cmd`: прямые `sc stop`/`sc delete` для Traceless-service и AmneziaWGTunnel$Traceless вместо несуществующей тулзы.
  - Это чинит ошибку установки 9009 и runtime-ошибку 103.
- В exe уже зашита версия 5.1.1.13 (проверено в ресурсах).
- Пользователь должен был протестировать установщик — СПРОСИ, встала ли служба `sc query Traceless-service` в RUNNING и ушла ли ошибка 103. Если есть фидбек — сначала разберись с ним.

## Окружение

- Windows, PowerShell. НЕТ git, НЕТ rg — используй PowerShell (Select-String, Get-ChildItem). НЕЛЬЗЯ `&&` в командах.
- Пользователь общается по-русски, нетерпелив к долгим сборкам — давай прогресс-апдейты.
- Не обещать «неблокируемость Роскомнадзором» — честная формулировка: повышенная устойчивость к DPI.

## Текущие задачи (запрос пользователя от последнего сообщения)

Пользователь показал скриншот панели клиента (bottom-sheet `ShareClientInfoSheet`): кнопки «Переименовать»/«Отозвать» обрезаны у нижнего края экрана. Задачи:

### 1. Фикс кнопок в ShareClientInfoSheet (простой, делать первым)

Файл: `client/ui/qml/Components/ShareClientInfoSheet.qml`, базовый контрол: `client/ui/qml/Controls2/SheetType.qml` (~226 строк, уже читан).

Диагноз: в SheetType.qml Flickable имеет `contentHeight: Math.max(height, root.expandedHeight)` и `interactive: contentHeight > height + 1`. `expandedHeight` в ShareClientInfoSheet считается вручную (`content.implicitHeight + 16 + safeAreaBottomMargin`) и занижается относительно реальной высоты контента → скролл не включается, кнопки уходят за край экрана без возможности до них добраться. Плюс `clip: interactive` — контент просто рисуется за экраном.

Правильный фикс: в SheetType.qml сделать так, чтобы contentHeight брался из РЕАЛЬНОЙ высоты контента (например, `sheetContent.childrenRect.height` или implicitHeight первого ребёнка), а не из expandedHeight; clip включать всегда. Проверить, что drag-поведение листа не ломается (dragArea MouseArea поверх). Протестировать нельзя без GUI — минимально инвазивно и логически аккуратно.

### 2. Диаграмма потребления сети для каждого пользователя

ВАЖНО: графика по времени в природе нет — AWG/WireGuard отдаёт только кумулятивные rx/tx байты с момента последнего handshake. Варианты:
- (а) quick win: в ShareClientInfoSheet добавить визуальные полосы rx vs tx (custom QML Rectangle-полосы или Canvas), данные уже приходят строками dataReceived/dataSent — надо пробросить сырые байты. Ищи в C++ модели client management (ui/models, роль данных клиента) — данные для листа собираются в `client/ui/qml/Pages2/PageShare.qml` в функции `show(index, data)` у `clientInfoDrawer` (там dataReceived/dataSent/allowedIps/latestHandshake/creationDate/clientId/clientName). Найди, откуда data — вероятно ClientManagementModel/ExportController, есть ли сырые байты или только форматированные строки. Если только строки — добавить роль с сырыми байтами.
- (б) полноценная история: сняпшоты счётчиков на клиенте при каждом опросе + хранение локально (QSettings/SQLite) + график. Обсудить с пользователем объём.

### 3. Диаграмма потребления сервера (агрегат по всем пирам)

Суммировать rx/tx всех пиров — либо в C++ модели добавить aggregate-свойства, либо в QML при итерации. Показать на странице списка клиентов (PageShare.qml) — например, сводная карточка/полоса вверху. Согласовать размещение с пользователем, если неочевидно.

### 4. Пересборка

После правок: `deploy\build.bat -i ifw`, проверить, что инсталлер пересоздался. QML зашит в qrc — без пересборки изменений не будет.

## Полезное

- Полная история прошлых сессий: `C:\Users\Envo\AppData\Roaming\devin\cli\summaries\history_614fc920731d4d14.md` (и history_96db4359c4dc44e7.md) — читать только если чего-то не хватает.
- После завершения задач удали этот HANDOFF.md (или обнови).
