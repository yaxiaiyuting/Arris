/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.i18n

internal val Strings.rooms: TogetherStrings get() = TogetherStrings(this)

/** The invitation and the session stay intact when the app language changes. */
@JvmInline
internal value class TogetherStrings(private val language: Strings) {
    private fun pick(
        simplified: String, traditional: String, english: String, japanese: String,
        korean: String, german: String, russian: String,
    ): String = when {
        language === zhCN -> simplified
        language === zhTW -> traditional
        language === jpJP || language === jpMY -> japanese
        language === koNK -> korean
        language === deDE -> german
        language === ruRU -> russian
        else -> english
    }

    val invite get() = pick(
        "创建房间邀请朋友，或输入房间码加入。",
        "建立房間邀請朋友，或輸入房間碼加入。",
        "Create a room for friends or enter a code to join.",
        "ルームを作って友達を招待するか、コードで参加できます。",
        "방을 만들어 친구를 초대하거나 코드로 참여하세요.",
        "Erstelle einen Raum oder tritt mit einem Code bei.",
        "Создайте комнату или войдите по коду.",
    )
    val privacy get() = pick(
        "各自播放，账号留在自己的设备上。",
        "各自播放，帳號留在自己的裝置上。",
        "Each device plays the music using its own account.",
        "各端末で自分のアカウントを使って再生します。",
        "각 기기에서 자신의 계정으로 재생해요.",
        "Alle hören über ihr eigenes Gerät und Konto.",
        "Каждый слушает со своего устройства и аккаунта.",
    )
    val relay get() = pick("中继", "中繼", "Relay", "中継", "중계", "Relay", "Сервер")
    val lan get() = pick("局域网", "區域網路", "LAN", "LAN", "LAN", "LAN", "LAN")
    val field get() = pick(
        "房间邀请或地址", "房間邀請或位址", "Room code or address", "ルームコードまたはアドレス",
        "방 코드 또는 주소", "Raumcode oder Adresse", "Код или адрес комнаты",
    )
    val code get() = pick(
        "输入房间码", "輸入房間碼", "Enter room code", "ルームコードを入力",
        "방 코드 입력", "Raumcode eingeben", "Введите код комнаты",
    )
    val address get() = pick(
        "主机 IP:端口", "主機 IP:連接埠", "Host IP:port", "ホスト IP:ポート",
        "호스트 IP:포트", "Host-IP:Port", "IP узла:порт",
    )
    val token get() = pick(
        "IP:端口#令牌", "IP:連接埠#權杖", "IP:port#token", "IP:ポート#トークン",
        "IP:포트#토큰", "IP:Port#Token", "IP:порт#токен",
    )
    val relayHint get() = pick(
        "不同网络也能听，双方需使用同一个中继。",
        "不同網路也能聽，雙方需使用同一個中繼。",
        "Use the same relay on both devices, even on different networks.",
        "違うネットワークでも、同じ中継サーバーを指定すれば一緒に聴けます。",
        "서로 다른 네트워크에서도 같은 중계 서버를 사용하세요.",
        "Nutzt denselben Relay-Server, auch in verschiedenen Netzen.",
        "Выберите один сервер на обоих устройствах. Сети могут быть разными.",
    )
    val lanHint get() = pick(
        "连接同一个 Wi-Fi 或热点，直接同步播放。",
        "連上同一個 Wi-Fi 或熱點，直接同步播放。",
        "Connect to the same Wi-Fi or hotspot to sync directly.",
        "同じ Wi-Fi またはテザリングに接続して直接同期します。",
        "같은 Wi-Fi나 핫스팟에 연결해 직접 동기화하세요.",
        "Verbindet beide Geräte mit demselben WLAN oder Hotspot.",
        "Подключитесь к одной сети Wi-Fi или точке доступа.",
    )
    val p2pHint get() = pick(
        "设备直接连接。若网络限制直连，请改用中继。",
        "裝置直接連線。若網路限制直連，請改用中繼。",
        "Connect directly. If either network blocks it, use a relay.",
        "端末同士で直接接続します。接続できない場合は中継を使ってください。",
        "기기끼리 직접 연결해요. 연결이 차단되면 중계를 사용하세요.",
        "Direkte Verbindung. Falls das Netzwerk sie blockiert, nutzt ein Relay.",
        "Прямое подключение. Если сеть его блокирует, используйте сервер.",
    )
    val create get() = pick("创建房间", "建立房間", "Create room", "ルーム作成", "방 만들기", "Raum erstellen", "Создать")
    val join get() = pick("加入房间", "加入房間", "Join room", "参加する", "참여하기", "Beitreten", "Войти")
    val scan get() = pick("查找房间", "搜尋房間", "Find rooms", "ルームを探す", "방 찾기", "Räume suchen", "Найти комнаты")
    val scanning get() = pick("正在查找…", "正在搜尋…", "Searching…", "検索中…", "검색 중…", "Suche läuft…", "Поиск…")
    val rooms get() = pick("活跃房间", "使用中的房間", "Active rooms", "公開ルーム", "활성 방", "Aktive Räume", "Активные комнаты")
    val settings get() = pick(
        "中继设置", "中繼設定", "Relay settings", "中継設定",
        "중계 설정", "Relay-Einstellungen", "Настройки сервера",
    )
    val edit get() = pick(
        "编辑中继地址", "編輯中繼位址", "Edit relay address", "中継先を編集",
        "중계 주소 편집", "Relay-Adresse ändern", "Изменить адрес сервера",
    )
    val collapse get() = pick(
        "收起中继设置", "收合中繼設定", "Close relay settings", "中継設定を閉じる",
        "중계 설정 닫기", "Einstellungen schließen", "Свернуть настройки",
    )
    val base get() = pick("中继地址", "中繼位址", "Relay address", "中継先", "중계 주소", "Relay-Adresse", "Адрес сервера")
    val fixed get() = pick(
        "中继固定 IP", "中繼固定 IP", "Fixed relay IP", "固定 IP アドレス",
        "고정 중계 IP", "Feste Relay-IP", "Фиксированный IP сервера",
    )
    val ipHint get() = pick(
        "固定 IP 可留空，仅在域名解析异常时填写。",
        "固定 IP 可留空，僅在網域解析異常時填寫。",
        "Leave the IP blank unless DNS resolution fails.",
        "名前解決に失敗した場合のみ IP を指定します。",
        "도메인 이름을 확인할 수 없을 때만 IP를 입력하세요.",
        "IP nur bei Problemen mit der Namensauflösung angeben.",
        "Указывайте IP только при ошибке DNS.",
    )
    val save get() = pick("保存", "儲存", "Save", "保存", "저장", "Speichern", "Сохранить")
    val reset get() = pick("恢复默认", "還原預設", "Reset", "初期値に戻す", "초기화", "Zurücksetzen", "Сбросить")
    val diag get() = pick("连接诊断", "連線診斷", "Connection details", "接続診断", "연결 진단", "Verbindungsdiagnose", "Диагностика")
    val host get() = pick("房主", "房主", "Host", "ホスト", "방장", "Gastgeber", "Ведущий")
    val online get() = pick("在线", "在線", "Online", "オンライン", "접속 중", "Online", "В сети")
    val next get() = pick("接下来", "下一首", "Up next", "次の曲", "다음 곡", "Als Nächstes", "Далее")
    val copy get() = pick("复制邀请", "複製邀請", "Copy invite", "招待をコピー", "초대 복사", "Einladung kopieren", "Копировать код")
    val leave get() = pick("退出房间", "退出房間", "Leave room", "退出", "나가기", "Verlassen", "Выйти")
    val copied get() = pick(
        "已复制邀请", "已複製邀請", "Invite copied", "招待をコピーしました",
        "초대를 복사했어요", "Einladung kopiert", "Код скопирован",
    )
    val updated get() = pick(
        "已保存中继地址", "已儲存中繼位址", "Relay address saved", "中継先を保存しました",
        "중계 주소를 저장했어요", "Relay-Adresse gespeichert", "Адрес сохранён",
    )
    val restored get() = pick(
        "已恢复默认中继", "已還原預設中繼", "Default relay restored", "既定の中継先に戻しました",
        "기본 중계 주소로 복원했어요", "Standard-Relay wiederhergestellt", "Восстановлен исходный сервер",
    )
    val unreachable get() = pick(
        "无法连接中继", "無法連上中繼", "Relay unavailable", "中継先に接続できません",
        "중계 서버에 연결할 수 없어요", "Relay nicht erreichbar", "Сервер недоступен",
    )
    val failed get() = pick("查找失败", "搜尋失敗", "Search failed", "検索失敗", "검색 실패", "Suche fehlgeschlagen", "Ошибка поиска")
    val alternative get() = pick(
        "可尝试局域网或 P2P。", "可嘗試區域網路或 P2P。", "Try LAN or P2P.", "LAN または P2P をお試しください。",
        "LAN 또는 P2P를 시도해 보세요.", "Versuche LAN oder P2P.", "Попробуйте LAN или P2P.",
    )
}
