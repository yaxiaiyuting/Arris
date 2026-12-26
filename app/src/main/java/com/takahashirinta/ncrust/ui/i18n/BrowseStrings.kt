/* Copyright (c) 2026 yaxiaiyuting. Arris fork modification, GPL-3.0. */
package com.takahashirinta.ncrust.ui.i18n

/** The tab labels stay short. Full titles and calls to action have room to be specific. */
internal data class BrowseStrings(
    val library: String,
    val discover: String,
    val recognize: String,
    val recognizeHint: String,
    val together: String,
    val togetherHint: String,
    val findMusic: String,
    val offlineHint: String,
    val discoverTab: String,
    val profileTab: String,
    val statsTab: String,
    val playlistLogin: String,
)

// Read the same composition-local language as the rest of the page, including live changes.
internal val Strings.browse: BrowseStrings
    get() = browseStringsForCode(languagePresets.firstOrNull { it.strings === this }?.code ?: "zh-CN")

internal fun browseStringsForCode(code: String) = when (code) {
    "zh-CN" -> BrowseStrings(
        "音乐库", "发现音乐", "听歌识曲", "识别身边的歌", "一起听", "和朋友同步听",
        "搜索音乐", "查看这台设备上已缓存的音乐片段。",
        "发现", "我的", "统计", "登录后即可查看你的歌单",
    )
    "zh-TW" -> BrowseStrings(
        "音樂庫", "探索音樂", "聽歌識曲", "辨識身邊的歌", "一起聽", "和朋友同步聽",
        "搜尋音樂", "查看這部裝置上已快取的音樂片段。",
        "探索", "我的", "統計", "登入後即可查看你的歌單",
    )
    "ja-JP" -> BrowseStrings(
        "ライブラリ", "見つける", "曲を認識", "流れている曲を検索", "一緒に聴く", "友達と再生を同期",
        "音楽を検索", "この端末にキャッシュされた音楽を確認できます。",
        "見つける", "マイページ", "統計", "ログインしてプレイリストを表示",
    )
    "ja-MY" -> BrowseStrings(
        "音樂庫", "音樂 探", "曲 識別", "周圍 曲 探", "共 聽", "友 共 再生",
        "音樂 檢索", "端末 保存 曲 斷片 見。",
        "探索", "吾人", "統計", "登入 後 歌集 見",
    )
    "ko-KP" -> BrowseStrings(
        "음악보관함", "음악 찾기", "음악 인식", "들리는 노래 찾기", "함께 듣기", "벗들과 동시 재생",
        "음악 검색", "이 기기에 저장된 음악의 일부분을 보세요.",
        "찾기", "나의 정보", "통계", "가입하여 연주목록을 보세요",
    )
    "de-DE" -> BrowseStrings(
        "Mediathek", "Entdecken", "Musik erkennen", "Was läuft gerade?", "Zusammen hören", "Mit Freunden hören",
        "Musik suchen", "Sieh dir die auf diesem Gerät gespeicherten Musikausschnitte an.",
        "Entdecken", "Profil", "Statistik", "Melde dich an, um deine Playlists zu sehen.",
    )
    "ru-RU" -> BrowseStrings(
        "Медиатека", "Обзор", "Узнать трек", "Что сейчас играет?", "Слушать вместе", "Включить для друзей",
        "Найти музыку", "Посмотрите фрагменты треков, сохранённые на этом устройстве.",
        "Обзор", "Профиль", "Итоги", "Войдите, чтобы увидеть свои плейлисты.",
    )
    else -> BrowseStrings(
        "Library", "Discover", "Recognize", "Identify a song", "Listen together", "Sync with friends",
        "Find music", "Browse music clips cached on this device.",
        "Discover", "Profile", "Stats", "Sign in to see your playlists.",
    )
}
