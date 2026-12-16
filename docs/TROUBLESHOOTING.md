# Troubleshooting

- **Game missing** — select the actual `SR2_pc.exe` in Settings. After reinstalling Windows a Steam library or GOG install may no longer be registered. Start the store client once. Close the game before connecting.
- **Room missing** — use the same version on both PCs. The host should leave the window open and share a fresh code. An unused room expires after ten minutes. When a session ends, create a new room.
- **Connected but the list is empty** — check Diagnostics on both computers. Confirm the host created a LAN campaign. Refresh with Space. Run **Test LAN broadcast**. A response confirms a round trip through both workers. The game still needs its own LAN session and a loaded mod. Direct P2P and Relayed describe the local route. Live ping measures a round trip through EOS. The separate broadcast check tests the LAN path.
- **Installed but not loaded** — restart after connecting. An existing graphics wrapper or loader is preserved. DXVK alone does not load ASI mods. Verify your existing ASI loader supports the scripts folder. Never overwrite a working DXVK or Juiced installation. If offered, enable Juiced's network binding option. A new hook log in `%LOCALAPPDATA%\SR2-EOS-join.log` confirms startup.
- **Remove** — disconnect and close the game, then choose **Settings → Remove game hook** before uninstalling the app. Only a recognized hook and an unchanged loader deployed by this app are removed. Keep any .ultor-backup files for rollback. Restore the previous juiced.ini manually only if you want to undo the optional change and have saved subsequent edits.
- If Windows Security blocks a download, leave it quarantined. Check its source and published hash. Do not add exclusions or disable protection.

## Помощь

- **Игра не найдена.** В параметрах выберите настоящий `SR2_pc.exe`. После переустановки Windows запись о папке игры могла исчезнуть. Откройте Steam или GOG и закройте игру перед подключением.
- **Комната не найдена.** Сверьте версии программ. Попросите друга оставить окно открытым и прислать новый код. Комната без второго игрока закрывается через десять минут.
- **Связь есть, а список пуст.** Хозяин должен создать кампанию по LAN. Гость обновляет список пробелом. На обоих ПК откройте **Диагностика → Проверить LAN**. Время в миллисекундах подтверждает обмен между программами. Для входа в кампанию ещё нужен загруженный мод. Пинг обновляется автоматически и показывает время обмена через EOS. Отдельная проверка LAN охватывает и виртуальные адаптеры.
- **Мод установлен, но не загружен.** Запустите игру заново после подключения. Если стоит DXVK, сохраните его файлы и проверьте, что ваш ASI-загрузчик читает папку scripts. Сам DXVK файлы ASI не загружает. При наличии Juiced включите предложенную привязку сети. Свежий журнал `%LOCALAPPDATA%\SR2-EOS-join.log` подтверждает запуск мода.
- **Удаление.** Отключитесь и закройте игру. Перед удалением программы нажмите **Параметры → Удалить мод**. Резервные копии .ultor-backup остаются для отката. Настройку Juiced можно вернуть из копии, сохранив последующие изменения.
- Если Защитник Windows заблокировал файл, оставьте его в карантине. Сверьте источник и контрольную сумму. Не отключайте защиту и не добавляйте исключений.
