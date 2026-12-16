<div align="center">
  <img src="apps/launcher/public/favicon.png" width="56" alt="">
  <h1>Ultor Relay</h1>
  <p><strong>Совместная кампания Saints Row 2 в Steam и GOG</strong><br>Один код комнаты соединяет два ПК с Windows для игры по локальной сети через интернет.</p>
  <p><a href="README.md">English</a> &nbsp;|&nbsp; <strong>Русский</strong></p>
  <p>
    <img alt="Windows x64" src="https://img.shields.io/badge/Windows-x64-2366B1?style=flat-square">
    <a href="https://www.rust-lang.org/"><img alt="Rust" src="https://img.shields.io/badge/Rust-native-34363A?style=flat-square&amp;logo=rust"></a>
    <a href="https://v2.tauri.app/"><img alt="Tauri 2" src="https://img.shields.io/badge/Tauri-v2-116B7B?style=flat-square&amp;logo=tauri&amp;logoColor=white"></a>
    <a href="https://github.com/depthsore-afk/ultor-relay/releases/latest"><img alt="Выпуск для Windows" src="https://img.shields.io/badge/Release-Windows-374151?style=flat-square&amp;logo=github"></a>
    <a href="#лицензия"><img alt="Лицензия не указана" src="https://img.shields.io/badge/License-unspecified-686D76?style=flat-square"></a>
  </p>
  <a href="https://github.com/depthsore-afk/ultor-relay/releases/latest"><img alt="Скачать Ultor Relay для Windows" src="https://img.shields.io/badge/Скачать_для_Windows-202328?style=for-the-badge&amp;logo=github&amp;logoColor=white"></a>
  <p><a href="https://github.com/depthsore-afk/ultor-relay/actions/workflows/ci.yml?query=branch%3Amain+event%3Apush">Тестовые сборки</a> &nbsp;·&nbsp; <a href="docs/TROUBLESHOOTING.md#помощь">Помощь</a> &nbsp;·&nbsp; <a href="docs/BUILDING.md">Сборка из исходников</a></p>
</div>

> **До первого выпуска** откройте «Тестовые сборки», выберите успешную сборку ветки main и скачайте **Ultor-Relay** в разделе **Artifacts**. Потребуется войти в GitHub. Кнопка скачивания заработает после выхода первой стабильной версии.

## Быстрый старт

Обоим игрокам нужны 64-разрядная Windows, своя копия Saints Row 2 и одинаковая версия Ultor Relay. Создать комнату может любой из вас.

1. **Скачайте и запустите.** Закройте игру. Запустите установщик **Setup** или полностью распакуйте архив **Portable** и откройте **Ultor-Relay.exe**. Если появится запрос, укажите файл `SR2_pc.exe`.
2. **Поделитесь кодом.** Нажмите **Создать комнату** и отправьте код другу в личном сообщении. Друг вставляет код и нажимает **Войти**. Подтвердите запрос Windows для сетевого компонента.
3. **Начните игру.** После подключения игра откроется сама. Если автозапуск выключен, нажмите **Запустить игру**. Оставьте лаунчер открытым. В совместной кампании хозяин создаёт игру по локальной сети, а гость обновляет список и подключается.

**Список игр пуст?** На обоих ПК откройте **Диагностику**, убедитесь, что мод загружен, и нажмите **Проверить LAN**. [Помощь и удаление мода →](docs/TROUBLESHOOTING.md#помощь)

## Как это работает

Лаунчер находит игру, устанавливает сетевой мод и объединяет игроков в комнате Epic Online Services. Для игровых пакетов используется отдельное соединение.

```mermaid
flowchart LR
  A["Saints Row 2 · Хозяин"] <--> B["Wintun"]
  B <-->|"EOS P2P"| C["Wintun"]
  C <--> D["Saints Row 2 · Гость"]
```

EOS пытается соединить вас напрямую. Если одна из сетей этого не позволяет, трафик может идти через сервер Epic. В **Диагностике** видны текущий маршрут и пинг. Кнопка **Проверить LAN** отдельно проверяет обмен через виртуальные адаптеры. [Подробнее об устройстве программы →](docs/ARCHITECTURE.md)

## Лицензия

Лицензия исходного кода проекта пока не указана. Для сторонних компонентов действуют [собственные условия](THIRD_PARTY_NOTICES.md). Ultor Relay — независимый проект сообщества. Файлы игры в комплект не входят.
