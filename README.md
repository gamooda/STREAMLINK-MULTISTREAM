# Streamlink Multistream

Лёгкий Windows-плеер на Rust и Tauri 2. Интерфейс собран на обычных HTML, CSS и JavaScript без React и frontend-сборщика.

## Возможности

- Twitch, Kick, VK Video Live, GoodGame и W.TV в списке каналов.
- Один активный поток через Streamlink и VLC.
- Сохранение каналов и качества в `channels.json`.
- Статусы эфира, названия трансляций, категории и аватары с локальным кэшем.
- NASRAL: 15 профилей, последовательная проверка платформ и индикатор текущей проверки.
- Пауза, громкость, mute и полноэкранный режим.
- Компактная боковая панель с аватарами.

## Запуск

Скачайте portable ZIP и запустите `StreamlinkMultistream.exe`. Папка `resources` содержит VLC и Streamlink. NSIS-установщик также доступен в Releases.

Данные пользователя сохраняются рядом с приложением, если папка доступна для записи, иначе в профиле AppData.

## Сборка

Требуются Rust stable, MSVC Build Tools, Node.js 22, NSIS и 7-Zip. Frontend не требует npm install или сборки.

```powershell
npm install --global @tauri-apps/cli@2
tauri build --bundles nsis
```

GitHub Actions собирает portable ZIP и NSIS installer для Windows. Успешная сборка `main` автоматически обновляет Release `latest`.
