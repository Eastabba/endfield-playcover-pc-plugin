// Localized labels for the plugin-owned PC settings UI. Keep these values in sync with the UI fixture.
#pragma once

#import <Foundation/Foundation.h>
#include <cstdint>
#include <optional>
#include <string_view>

// Common.Beyond.dll: Beyond.GEnums.EnvLang, verified in the Steam and iOS
// 1.7.2 metadata. MAX and ALL are sentinels, outside the selectable range.
enum class UFRPCLanguage : uint8_t { CN, EN, JP, KR, TC, MX, BR, FR, DE, RU, IT, ID, TH, VN, Count };

inline constexpr const char* kUFRPCLanguageCodes[] = {
    "CN", "EN", "JP", "KR", "TC", "MX", "BR", "FR", "DE", "RU", "IT", "ID", "TH", "VN"
};
inline constexpr size_t kUFRPCLanguageCount = static_cast<size_t>(UFRPCLanguage::Count);
static_assert(sizeof(kUFRPCLanguageCodes) / sizeof(*kUFRPCLanguageCodes) == kUFRPCLanguageCount);

static inline std::optional<UFRPCLanguage> ufr_pc_l10n_language(int32_t value)
{
    if (value < 0 || value >= static_cast<int32_t>(UFRPCLanguage::Count)) return std::nullopt;
    return static_cast<UFRPCLanguage>(value);
}

enum class UFRPCText {
    Resolution,
    DisplayMode,
    Fullscreen,
    Windowed,
    RenderScale,
    AmbientOcclusion,
    ContactShadows,
    VegetationDensity,
    Sharpening,
    Off,
    Quality,
    Balanced,
    Performance,
    Ultra,
    Extreme,
    On,
    Current,
    Next,
    Native,
    PanelMax,
    Supersampling,
    SuperResolution,
    FrameGeneration,
    Experimental,
    Target,
    RayTracing,
    Ready,
    RTRequiresRestart,
    FrameRateLimit,
    FPS,
    GameDefault,
    MobileDefault,
    BackgroundLimit,
    SceneLOD,
    LODMedium,
    LODHigh,
    LODVeryHigh,
    ActorLOD,
    ActorsOnly,
    ActorsAndEnemies,
    SceneFeatures,
    SceneStandard,
    SceneFull,
    ShadowResolution,
    SelfShadow,
    DisableTAAUSharpen,
    DisableAllSharpen,
    KeyboardBindings,
    BindingCount,
    NativeSettings,
    Count
};

// Columns follow EnvLang. Shared UI terms come from SettingTabTable,
// QualitySubSettingTable and QualitySubSettingOptionTable joined by I18nText.id
// to I18nTextTable_<language> in Steam VFS 42A8FCA6. MetalFX and custom options
// use plugin translations, retaining the established simplified Chinese UI.
inline constexpr const char* kUFRPCStrings[][kUFRPCLanguageCount] = {
    // Resolution
    {"分辨率", "Resolution", "解像度", "해상도", "解析度", "Resolución", "Resolução",
     "Résolution", "Auflösung", "Разрешение", "Risoluzione", "Resolusi", "ความ\u200bละเอียด", "Độ phân giải"},
    // DisplayMode
    {"显示模式", "Display Mode", "表示モード", "표시 모드", "顯示模式", "Modo de visualización", "Modo de Exibição",
     "Mode d'affichage", "Anzeigemodus", "Режим отображения", "Modalità di visualizzazione", "Mode Tampilan", "โหม\u200bด\u200bการแสดง\u200bผล", "Chế Độ Hiển Thị"},
    // Fullscreen
    {"全屏", "Fullscreen", "フルスクリーン", "전체 화면", "全螢幕", "Pantalla completa", "Tela Cheia",
     "Plein écran", "Vollbildschirm", "Полноэкранный", "Schermo intero", "Layar Penuh", "เต็ม\u200bหน้าจอ", "Toàn Màn Hình"},
    // Windowed
    {"窗口", "Windowed", "ウィンドウ", "창 모드", "視窗化", "Ventana", "Janela",
     "Fenêtré", "Fenstermodus", "Оконный", "Finestra", "Jendela", "หน้าต่าง", "Cửa Sổ"},
    // RenderScale
    {"渲染倍率", "Render Scale", "レンダリング倍率", "렌더링 스케일", "渲染比例", "Escala de renderizado", "Escala de Renderização",
     "Échelle", "Rendering-Maßstab", "Масштаб рендеринга", "Scala di rendering", "Skala Render", "เรน\u200bเดอร์ส\u200bเกล", "Tỷ lệ kết xuất"},
    // AmbientOcclusion
    {"环境光遮蔽", "Ambient Occlusion", "アンビエントオクルージョン", "환경광 차폐", "環境光遮蔽", "Oclusión ambiental", "Oclusão Ambiental",
     "Occlusion ambiante", "Umgebungsverdeckung", "Окружающее затенение", "Occlusione ambientale", "Oklusi Lingkungan", "การจำลอง\u200bแสง\u200bเงา\u200bระหว่าง\u200bวัตถุ", "Đổ Bóng Môi Trường"},
    // ContactShadows
    {"接触阴影", "Contact Shadows", "コンタクトシャドウ", "접촉 그림자", "接觸陰影", "Sombras de contacto", "Sombras de Contato",
     "Ombres de contact", "Kontaktschatten", "Контактные тени", "Ombre di contatto", "Bayangan Kontak", "เงา\u200bตกกระ\u200bทบ", "Bóng Tiếp Xúc"},
    // VegetationDensity
    {"植被密度", "Vegetation Density", "植物の密度", "식생 밀도", "植被密度", "Densidad de vegetación", "Densidade da Vegetação",
     "Densité de la végétation", "Vegetationsdichte", "Плотность растительности", "Densità vegetazione", "Kepadatan Vegetasi", "ความหนาแน่น\u200bของ\u200bพืชพรรณ", "Mật Độ Thảm Thực Vật"},
    // Sharpening
    {"画面锐化", "Sharpening", "シャープネス", "샤프닝 강도", "銳化程度", "Afilado", "Nitidez",
     "Accentuation", "Schärfe", "Повышение резкости", "Nitidezza", "Penajaman", "ความคม\u200bชัด", "Làm Nét"},
    // Off
    {"关闭", "Off", "OFF", "OFF", "關閉", "Off", "Desl.",
     "Non", "Aus", "Выкл.", "Off", "Off", "ปิด", "Tắt"},
    // Quality
    {"质量", "Quality", "品質優先", "품질", "品質", "Calidad", "Qualidade",
     "Qualité", "Qualität", "Качество", "Qualità", "Kualitas", "คุณภาพ", "Chất lượng"},
    // Balanced
    {"平衡", "Balanced", "バランス", "균형", "平衡", "Balanceado", "Equilibrado",
     "Équilibré", "Ausgeglichen", "Баланс", "Bilanciato", "Seimbang", "สมดุล", "Cân Bằng"},
    // Performance
    {"性能", "Performance", "性能優先", "성능", "效能", "Desempeño", "Desempenho",
     "Performances", "Leistung", "Производительность", "Prestazioni", "Performa", "ประสิทธิภาพ", "Hiệu Suất"},
    // Ultra
    {"超高", "Very High", "最高", "매우 높음", "極高", "Muy alta", "Muito Alta",
     "Très élevée", "Sehr hoch", "Очень высок.", "Molto alta", "Sangat Tinggi", "สูง\u200bมาก", "Rất cao"},
    // Extreme
    {"极致", "Extreme", "最高画質", "익스트림", "極致", "Extremo", "Extremo",
     "Extrême", "Extrem", "Экстрим", "Estremo", "Ekstrem", "ขั้นสุด", "Cực đại"},
    // On (I18nText ID bytes 2ffe952d6f0f4d10)
    {"开启", "On", "ON", "ON", "開啟", "On", "Lig.",
     "Oui", "Ein", "Вкл.", "On", "On", "เปิด", "Bật"},
    // Current
    {"当前", "Current", "現在", "현재", "目前", "Actual", "Atual",
     "Actuel", "Aktuell", "Текущее", "Attuale", "Saat ini", "ปัจจุบัน", "Hiện tại"},
    // Next
    {"下一档", "Next option", "次の設定", "다음 설정", "下一檔", "Siguiente opción", "Próxima opção",
     "Option suivante", "Nächste Option", "Следующий вариант", "Opzione successiva", "Opsi berikutnya", "ตัวเลือกถัดไป", "Tùy chọn tiếp theo"},
    // Native
    {"原生", "Native", "ネイティブ", "네이티브", "原生", "Nativo", "Nativa",
     "Native", "Nativ", "Нативное", "Nativa", "Native", "ดั้งเดิม", "Gốc"},
    // PanelMax
    {"面板最高", "Panel maximum", "パネル最大", "패널 최대", "面板最高", "Máximo del panel", "Máximo do painel",
     "Maximum de la dalle", "Panelmaximum", "Максимум панели", "Massima del pannello", "Maksimum panel", "สูงสุดของจอ", "Tối đa của màn hình"},
    // Supersampling
    {"超采样", "Supersampling", "スーパーサンプリング", "슈퍼샘플링", "超取樣", "Supermuestreo", "Superamostragem",
     "Suréchantillonnage", "Supersampling", "Суперсэмплинг", "Supersampling", "Supersampling", "ซูเปอร์แซมปลิง", "Siêu lấy mẫu"},
    // SuperResolution
    {"MetalFX 超分辨率", "MetalFX Super Resolution", "MetalFX 超解像", "MetalFX 초해상도", "MetalFX 超解析度", "Superresolución MetalFX", "Super-Resolução MetalFX",
     "Super résolution MetalFX", "MetalFX-Superauflösung", "Суперразрешение MetalFX", "Super risoluzione MetalFX", "Resolusi Super MetalFX", "ความละเอียดสูง MetalFX", "Siêu phân giải MetalFX"},
    // FrameGeneration
    {"MetalFX 帧生成", "MetalFX Frame Generation", "MetalFX フレーム生成", "MetalFX 프레임 생성", "MetalFX 畫格生成", "Generación de fotogramas MetalFX", "Geração de quadros MetalFX",
     "Génération d’images MetalFX", "MetalFX Frame Generation", "Генерация кадров MetalFX", "Generazione di frame MetalFX", "Pembuatan Frame MetalFX", "การสร้างเฟรม MetalFX", "Tạo khung hình MetalFX"},
    // Experimental
    {"实验", "Experimental", "試験機能", "실험 기능", "實驗", "Experimental", "Experimental",
     "Expérimental", "Experimentell", "Эксперимент", "Sperimentale", "Eksperimental", "ทดลอง", "Thử nghiệm"},
    // Target
    {"目标", "Target", "目標", "목표", "目標", "Objetivo", "Meta",
     "Cible", "Ziel", "Цель", "Obiettivo", "Target", "เป้าหมาย", "Mục tiêu"},
    // RayTracing
    {"Metal 光线追踪", "Metal Ray Tracing", "Metal レイトレーシング", "Metal 레이 트레이싱", "Metal 光線追蹤", "Trazado de rayos Metal", "Rastreamento de raios Metal",
     "Ray tracing Metal", "Metal-Raytracing", "Трассировка лучей Metal", "Ray tracing Metal", "Penelusuran Sinar Metal", "Ray Tracing ของ Metal", "Dò tia Metal"},
    // Ready
    {"已就绪", "Ready", "準備完了", "준비 완료", "已就緒", "Listo", "Pronto",
     "Prêt", "Bereit", "Готово", "Pronto", "Siap", "พร้อม", "Sẵn sàng"},
    // RTRequiresRestart
    {"需开启 boot.config 并重启", "Enable in boot.config and restart", "boot.config で有効にして再起動", "boot.config에서 활성화 후 재시작", "需開啟 boot.config 並重新啟動", "Activa en boot.config y reinicia", "Ative em boot.config e reinicie",
     "Activer dans boot.config puis redémarrer", "In boot.config aktivieren und neu starten", "Включите в boot.config и перезапустите игру", "Attiva in boot.config e riavvia", "Aktifkan di boot.config lalu mulai ulang", "เปิดใน boot.config แล้วเริ่มเกมใหม่", "Bật trong boot.config rồi khởi động lại"},
    // FrameRateLimit
    {"帧率上限", "FPS Limit", "フレームレート上限", "FPS 제한", "FPS 上限", "Límite de FPS", "Limite de FPS",
     "Limite d’IPS", "FPS-Limit", "Ограничение частоты кадров", "Limite FPS", "Batas FPS", "ขีดจำกัด FPS", "Giới hạn FPS"},
    // FPS
    {"FPS", "FPS", "FPS", "FPS", "FPS", "FPS", "FPS",
     "IPS", "FPS", "кадр/с", "FPS", "FPS", "FPS", "FPS"},
    // GameDefault
    {"游戏默认", "Game default", "ゲーム既定", "게임 기본값", "遊戲預設", "Predeterminado del juego", "Padrão do jogo",
     "Par défaut du jeu", "Spielstandard", "По умолчанию", "Predefinito del gioco", "Bawaan game", "ค่าเริ่มต้นของเกม", "Mặc định của game"},
    // MobileDefault
    {"手机默认", "Mobile default", "モバイル既定", "모바일 기본값", "手機預設", "Predeterminado móvil", "Padrão do mobile",
     "Par défaut sur mobile", "Mobilstandard", "Мобильные настройки", "Predefinito mobile", "Bawaan seluler", "ค่าเริ่มต้นบนมือถือ", "Mặc định di động"},
    // BackgroundLimit
    {"后台节能限帧", "Background FPS Limit", "バックグラウンド FPS 制限", "백그라운드 FPS 제한", "背景省電限幀", "Límite de FPS en segundo plano", "Limite de FPS em segundo plano",
     "Limite d’IPS en arrière-plan", "FPS-Limit im Hintergrund", "Лимит кадров в фоне", "Limite FPS in background", "Batas FPS di Latar Belakang", "จำกัด FPS เบื้องหลัง", "Giới hạn FPS nền"},
    // SceneLOD
    {"场景 LOD 距离", "Scene LOD Distance", "シーン LOD 距離", "장면 LOD 거리", "場景 LOD 距離", "Distancia LOD de escena", "Distância de LOD de cena",
     "Distance de LOD de la scène", "Szenen-LOD-Distanz", "Дальность LOD сцены", "Distanza LOD scena", "Jarak LOD Adegan", "ระยะ LOD ของฉาก", "Khoảng cách LOD cảnh"},
    // LODMedium
    {"PC 中档", "PC Medium", "PC 中", "PC 중간", "PC 中等", "PC medio", "PC médio",
     "PC moyen", "PC Mittel", "ПК, средняя", "PC medio", "PC Sedang", "PC ปานกลาง", "PC Vừa"},
    // LODHigh
    {"PC 高档", "PC High", "PC 高", "PC 높음", "PC 高", "PC alto", "PC alto",
     "PC élevé", "PC Hoch", "ПК, высокая", "PC alto", "PC Tinggi", "PC สูง", "PC Cao"},
    // LODVeryHigh
    {"PC 极高", "PC Very High", "PC 最高", "PC 매우 높음", "PC 極高", "PC muy alto", "PC muito alto",
     "PC très élevé", "PC Sehr hoch", "ПК, очень высокая", "PC molto alto", "PC Sangat Tinggi", "PC สูงมาก", "PC Rất cao"},
    // ActorLOD
    {"角色与怪物近景高模", "Nearby Character & Monster Detail", "キャラクター・モンスターの近距離モデル", "캐릭터·몬스터 근접 모델", "角色與怪物近景高模", "Detalle de personajes y monstruos cercanos", "Detalhe de personagens e monstros próximos",
     "Détail des personnages et monstres proches", "Figuren- und Monsterdetails im Nahbereich", "Детализация персонажей и монстров вблизи", "Dettaglio di personaggi e mostri vicini", "Detail Karakter dan Monster Terdekat", "รายละเอียดตัวละครและมอนสเตอร์ระยะใกล้", "Chi tiết nhân vật và quái vật ở gần"},
    // ActorsOnly
    {"仅角色", "Characters only", "キャラクターのみ", "캐릭터만", "僅角色", "Solo personajes", "Só personagens",
     "Personnages seulement", "Nur Figuren", "Только персонажи", "Solo personaggi", "Hanya Karakter", "เฉพาะตัวละคร", "Chỉ nhân vật"},
    // ActorsAndEnemies
    {"角色与怪物", "Characters and monsters", "キャラクターとモンスター", "캐릭터와 몬스터", "角色與怪物", "Personajes y monstruos", "Personagens e monstros",
     "Personnages et monstres", "Figuren und Monster", "Персонажи и монстры", "Personaggi e mostri", "Karakter dan Monster", "ตัวละครและมอนสเตอร์", "Nhân vật và quái vật"},
    // SceneFeatures
    {"PC 场景管线增强", "PC Scene Enhancements", "PC シーン描画の強化", "PC 장면 렌더링 향상", "PC 場景管線增強", "Mejoras de escena de PC", "Melhorias de cena do PC",
     "Améliorations de scène PC", "PC-Szenenverbesserungen", "Улучшение сцен для ПК", "Migliorie scene PC", "Peningkatan Adegan PC", "การปรับปรุงฉากแบบ PC", "Tăng cường cảnh PC"},
    // SceneStandard
    {"标准 PC（地表/植被/水雨/光影）", "Standard PC (ground, vegetation, water, rain, lighting)", "標準 PC（地表・植生・水・雨・ライティング）", "표준 PC (지형, 식생, 물, 비, 조명)", "標準 PC（地表／植被／水雨／光影）", "PC estándar (terreno, vegetación, agua, lluvia, iluminación)", "PC padrão (terreno, vegetação, água, chuva, iluminação)",
     "PC standard (sol, végétation, eau, pluie, éclairage)", "PC-Standard (Boden, Vegetation, Wasser, Regen, Licht)", "Стандарт ПК (ландшафт, растительность, вода, дождь, свет)", "PC standard (terreno, vegetazione, acqua, pioggia, luci)", "PC Standar (tanah, vegetasi, air, hujan, pencahayaan)", "PC มาตรฐาน (พื้น พืชพรรณ น้ำ ฝน แสง)", "PC tiêu chuẩn (địa hình, cây cỏ, nước, mưa, ánh sáng)"},
    // SceneFull
    {"完整 PC（含体积雾）", "Full PC (with volumetric fog)", "完全 PC（ボリュームフォグ込み）", "전체 PC (볼류메트릭 안개 포함)", "完整 PC（含體積霧）", "PC completo (con niebla volumétrica)", "PC completo (com névoa volumétrica)",
     "PC complet (avec brouillard volumétrique)", "PC komplett (mit volumetrischem Nebel)", "Полный режим ПК (с объёмным туманом)", "PC completo (con nebbia volumetrica)", "PC Lengkap (dengan kabut volumetrik)", "PC เต็มรูปแบบ (รวมหมอกเชิงปริมาตร)", "PC đầy đủ (có sương mù thể tích)"},
    // ShadowResolution
    {"阴影精度", "Shadow Resolution", "シャドウ解像度", "그림자 해상도", "陰影精度", "Resolución de sombras", "Resolução das sombras",
     "Résolution des ombres", "Schattenauflösung", "Разрешение теней", "Risoluzione ombre", "Resolusi Bayangan", "ความละเอียดของเงา", "Độ phân giải bóng"},
    // SelfShadow
    {"角色自阴影", "Character Self-Shadowing", "キャラクターのセルフシャドウ", "캐릭터 자체 그림자", "角色自陰影", "Autosombras de personajes", "Autossombras dos personagens",
     "Auto-ombrage des personnages", "Eigenschatten für Figuren", "Самозатенение персонажей", "Auto-ombreggiatura dei personaggi", "Bayangan Diri Karakter", "เงาบนตัวละคร", "Bóng đổ trên nhân vật"},
    // DisableTAAUSharpen
    {"关闭 TAAU 锐化", "Disable TAAU sharpening", "TAAU のシャープネスをオフ", "TAAU 샤프닝 끄기", "關閉 TAAU 銳化", "Desactivar el afilado de TAAU", "Desativar a nitidez do TAAU",
     "Désactiver l’accentuation TAAU", "TAAU-Schärfung aus", "Отключить резкость TAAU", "Disattiva nitidezza TAAU", "Nonaktifkan penajaman TAAU", "ปิดการเพิ่มความคมชัด TAAU", "Tắt làm nét TAAU"},
    // DisableAllSharpen
    {"关闭全部锐化", "Disable all sharpening", "すべてのシャープネスをオフ", "모든 샤프닝 끄기", "關閉所有銳化", "Desactivar todo el afilado", "Desativar toda a nitidez",
     "Désactiver toute accentuation", "Alle Schärfung aus", "Отключить повышение резкости", "Disattiva tutta la nitidezza", "Nonaktifkan semua penajaman", "ปิดการเพิ่มความคมชัดทั้งหมด", "Tắt mọi chế độ làm nét"},
    // KeyboardBindings
    {"PC 自定义按键页", "PC Key Binding Menu", "PC キー設定ページ", "PC 키 설정 메뉴", "PC 自訂按鍵頁", "Menú de teclas de PC", "Menu de teclas do PC",
     "Menu des touches PC", "PC-Tastenbelegung", "Меню клавиш ПК", "Menu tasti PC", "Menu Pengaturan Tombol PC", "เมนูตั้งค่าปุ่ม PC", "Menu gán phím PC"},
    // BindingCount
    {"48 项", "48 actions", "48 項目", "48개 항목", "48 項", "48 acciones", "48 ações",
     "48 actions", "48 Aktionen", "48 действий", "48 azioni", "48 aksi", "48 รายการ", "48 thao tác"},
    // NativeSettings
    {"PC 原生画面项（隐藏 DLSS/FSR）", "Native PC Graphics Options (hide DLSS/FSR)", "PC 版グラフィック項目（DLSS/FSR 非表示）", "PC 그래픽 항목 (DLSS/FSR 숨김)", "PC 原生畫面項（隱藏 DLSS/FSR）", "Opciones gráficas de PC (ocultar DLSS/FSR)", "Opções gráficas do PC (ocultar DLSS/FSR)",
     "Options graphiques PC (masquer DLSS/FSR)", "PC-Grafikoptionen (DLSS/FSR ausblenden)", "Настройки графики ПК (скрыть DLSS/FSR)", "Opzioni grafiche PC (nascondi DLSS/FSR)", "Opsi Grafis PC (sembunyikan DLSS/FSR)", "ตัวเลือกกราฟิก PC (ซ่อน DLSS/FSR)", "Tùy chọn đồ họa PC (ẩn DLSS/FSR)"},
};
static_assert(sizeof(kUFRPCStrings) / sizeof(*kUFRPCStrings) == static_cast<size_t>(UFRPCText::Count));

static inline NSString* ufr_pc_l10n_text(UFRPCText key, UFRPCLanguage language)
{
    return @(kUFRPCStrings[static_cast<size_t>(key)][static_cast<size_t>(language)]);
}

// Exact native titles supplement the stable settingIds when a row has a
// generated ID. Source keys are QualitySubSettingTable.settingId.
inline constexpr const char* kUFRPCNativeDuplicateTitles[][kUFRPCLanguageCount] = {
    // video_frame_rate
    {"帧率", "FPS", "フレームレート", "FPS", "FPS", "FPS", "FPS",
     "IPS", "FPS", "Частота кадров", "FPS", "FPS", "FPS", "FPS"},
    // video_quality_framegen
    {"帧生成", "Frame Generation", "フレーム生成", "프레임 생성", "畫格生成", "Generación de fotogramas", "Geração de Quadros",
     "Génération d'images", "Frame Generation", "Генерация кадров", "Generazione di frame", "Pembuatan Frame", "การ\u200bสร้าง\u200bเฟรม", "Tạo Khung Hình"},
    // video_quality_upscaler
    {"画质提升", "Image Enhancement", "画質向上", "화질 향상", "畫質提升", "Mejora de imagen", "Aprimoramento de Imagem",
     "Amélioration de l'image", "Bildoptimierung", "Улучшение изображения", "Ottimizzazione immagini", "Penguatan Gambar", "การปรับปรุง\u200bภาพ", "Cải Thiện Hình Ảnh"},
    // video_quality_sharpness
    {"锐化程度", "Sharpening", "シャープネス", "샤프닝 강도", "銳化程度", "Afilado", "Nitidez",
     "Accentuation", "Schärfe", "Повышение резкости", "Nitidezza", "Penajaman", "ความคม\u200bชัด", "Làm Nét"},
    // video_quality_qnss_framegen
    {"QNSS插帧", "QNSS Frame Interpolation", "QNSSフレーム生成", "QNSS 프레임 보간", "QNSS補幀", "Interpolación de fotogramas QNSS", "Interpolação de Quadros QNSS",
     "Interpolation d'images QNSS", "QNSS Frame Interpolation", "Интерполяция кадров QNSS", "Modalità Interpolazione fotogrammi QNSS", "Interpolasi Frame QNSS", "QNSS Frame Interpolation", "Nội Suy Khung Hình QNSS"},
    // video_quality_qnss_upscaler
    {"QNSS超分", "QNSS Super Resolution", "QNSS超解像", "QNSS 초해상도", "QNSS超解析度", "Superresolución QNSS", "Super-Resolução QNSS",
     "Super résolution QNSS", "QNSS Super Resolution", "Суперразрешение QNSS", "Modalità Super risoluzione QNSS", "Resolusi Super QNSS", "ความ\u200bละเอียด\u200bสูง\u200b QNSS", "Siêu Phân Giải QNSS"},
    // video_quality_ray_tracing
    {"光线追踪反射beta 仅部分场景生效", "Ray Tracing Reflection BETA (for certain scenes only)", "レイトレーシングの反射beta は一部のシーンでのみ有効です", "레이 트레이싱 반사의 베타 버전은 일부 필드에서만 적용됩니다.", "光線追蹤反射Beta 僅部分場景生效", "Reflejos con trazado de rayos BETA (solo para ciertas escenas)", "Reflexão do Rastreamento de Raios BETA (somente para algumas cenas)",
     "Réflexion par Ray Tracing BÊTA (pour certaines scènes uniquement)", "Ray-Tracing-Spiegelungen BETA (nur für bestimmte Szenen)", "Отражение с трассировкой лучей (BETA, только в некоторых сценах)", "BETA riflessi ray tracing (solo in alcune scene)", "Refleksi Penelusuran Sinar BETA (untuk adegan tertentu saja)", "ภาพสะท้อน\u200b Ray Tracing BETA (เฉพาะ\u200bบาง\u200bฉาก\u200bเท่านั้น\u200b)", "Phản Chiếu Dò Tia bản BETA (chỉ áp dụng cho một số cảnh nhất định)"},
    // video_quality_dlss_mode
    {"DLSS超分辨模式", "DLSS Super Resolution Mode", "DLSS超解像モード", "DLSS 초해상도 모드", "DLSS超解析度", "Modo de superresolución DLSS", "Modo de Super Resolução DLSS",
     "Mode super résolution DLSS", "DLSS-Superauflösungsmodus", "Режим суперразрешения DLSS", "Modalità Super Risoluzione DLSS", "Mode Super Resolusi DLSS", "โหม\u200bด\u200bความ\u200bละเอียด\u200bสูง\u200b DLSS", "Chế Độ Siêu Phân Giải DLSS"},
    // video_quality_fsr3_mode
    {"FSR3超分辨模式", "FSR3 Super Resolution Mode", "FSR3超解像モード", "FSR3 초해상도 모드", "FSR 3超解析度模式", "Modo de superresolución FSR3", "Modo de Super Resolução FSR3",
     "Mode Super Resolution FSR3", "FSR3 Super Resolution-Modus", "Режим суперразрешения FSR3", "Modalità Super Resolution FSR3", "Mode Resolusi Super FSR3", "โหม\u200bด\u200bความ\u200bละเอียด\u200bสูง\u200b FSR3", "Chế Độ Siêu Phân Giải FSR3"},
    // video_quality_dlssg_mode
    {"DLSS帧生成模式", "DLSS Frame Generation", "DLSSフレーム生成", "DLSS 프레임 생성 모드", "DLSS畫格生成", "Generación de fotogramas DLSS", "Geração de Quadros DLSS",
     "Génération d'images DLSS", "DLSS Frame Generation", "Генерация кадров DLSS", "Generazione di frame di NVIDIA DLSS", "Pembuatan Frame DLSS", "การ\u200bสร้าง\u200bเฟรม\u200b DLSS", "Tạo Khung Hình DLSS"},
    // video_quality_reflex
    {"NVIDIA Reflex 低延迟", "NVIDIA Reflex Low Latency", "NVIDIA Reflex 低遅延モード", "NVIDIA Reflex 저지연", "NVIDIA Reflex 低延遲", "NVIDIA Reflex: baja latencia", "Latência Baixa NVIDIA Reflex",
     "Faible latence NVIDIA Reflex", "NVIDIA Reflex geringe Latenz", "NVIDIA Reflex Low Latency", "NVIDIA Reflex a bassa latenza", "NVIDIA Reflex Latensi Rendah", "โหม\u200bด\u200bความหน่วง\u200bต่ำ\u200b NVIDIA Reflex", "NVIDIA Reflex Độ Trễ Thấp"},
};

static inline bool ufr_pc_l10n_is_duplicate_title(std::string_view title, UFRPCLanguage language)
{
    const auto index = static_cast<size_t>(language);
    for (const auto& titles : kUFRPCNativeDuplicateTitles)
        if (title == titles[index]) return true;
    for (auto key : {UFRPCText::Resolution, UFRPCText::RenderScale, UFRPCText::AmbientOcclusion,
                     UFRPCText::ContactShadows, UFRPCText::VegetationDensity}) {
        if (title == kUFRPCStrings[static_cast<size_t>(key)][index]) return true;
    }
    // Earlier Chinese clients used these shorter titles.
    if (language == UFRPCLanguage::CN)
        return title == "渲染精度" || title == "超分辨率" || title == "草地密度" ||
               title == "锐化" || title == "画面锐化";
    if (language == UFRPCLanguage::TC)
        return title == "渲染精度" || title == "超解析度" || title == "草地密度" ||
               title == "銳化" || title == "畫面銳化";
    return false;
}
