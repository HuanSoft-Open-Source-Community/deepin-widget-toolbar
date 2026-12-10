#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""生成天气组件内置地区库 regions.json（可复现，构建期绝不联网）。

数据来源
--------
1. GeoNames cities15000（CC BY 4.0）：中国地级行政区与全球主要城市的坐标；
   只抽取本库需要的城市子集，不把完整 dump 打进安装包。
2. Open-Meteo Geocoding（CC BY 4.0）：少量人工校准坐标（直辖市、厦门、三沙），
   数值固化在 CN_COORD_OVERRIDES 中，生成时不再联网。
3. Administrative-divisions-of-China（MIT，modood）：中国地级行政区划代码与名称，
   固定到下面的 MOD00D_COMMIT。
4. 拼音使用宿主 ICU（uconv -x Han-Latin）转写；多音字/习惯拼写由
   PINYIN_OVERRIDES / EN_OVERRIDES 校正。脚本不依赖第三方 Python 包。

可复现性
--------
下载文件按 SHA-256 固定版本；任何输入变化都会让脚本报错退出，需要人工确认后
更新常量。输出按固定顺序、固定精度写盘，同样输入必得同样字节。
生成器允许联网，但 CMake / deb 构建过程绝不调用它；regions.json 是签入产物。

用法
----
    python3 panel/tools/generate-regions.py             # 有缓存则直接用
    python3 panel/tools/generate-regions.py --refresh   # 重新下载并校验快照
    python3 panel/tools/generate-regions.py --check     # 只校验产物（离线）
    python3 panel/tools/generate-regions.py --no-download  # 缓存缺失即失败

缓存默认位于 $XDG_CACHE_HOME/deepin-widget-toolbar/regions 或
~/.cache/deepin-widget-toolbar/regions。
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unicodedata
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

# ---------------------------------------------------------------------------
# 固定的上游数据版本（改动需人工复核并同步 metadata.snapshot）
# ---------------------------------------------------------------------------

GEONAMES_URL = "https://download.geonames.org/export/dump/cities15000.zip"
GEONAMES_SHA256 = "a8d9b205f6aa6c6e9201ab001a9e649217cd49ac48bd4c8be49101063510b77b"
GEONAMES_SNAPSHOT = "2026-12-08"

MOD00D_COMMIT = "c49d495b40ac73eb1a66f6eeae5f8fd10696f035"
MOD00D_BASE = "https://raw.githubusercontent.com/modood/Administrative-divisions-of-China/master/dist"
MOD00D_FILES = {
    "cities.json": "3f569aaa0bfbeba72f1597657511c64f54107baae71710fef7146f390a41af32",
    "provinces.json": "a7e6a230102fee054daa7f63d91ca8da4320c11a2ddd4e5f093999b579fd7d4f",
}

OUTPUT_DEFAULT = Path(__file__).resolve().parents[2] / "panel/package/widgets/weather/regions.json"
MAX_OUTPUT_BYTES = 1024 * 1024 - 1
MIN_CHINESE = 300
MIN_INTERNATIONAL = 50
COORD_DECIMALS = 4  # 约 11 m，足够城市级定位，且避免无意义的假精度

# 地级行政区名后缀；自治州另按民族名截短（见 short_chinese_label）
CITY_SUFFIXES = ("特别行政区", "自治区", "自治州", "自治县", "地区", "林区", "盟", "市", "县")

ETHNIC_NAMES = (
    "蒙古", "藏", "朝鲜", "维吾尔", "壮", "回", "苗", "侗", "土家", "傣", "白",
    "彝", "哈尼", "傈僳", "羌", "景颇", "柯尔克孜", "哈萨克", "布依", "瑶", "黎",
    "佤", "拉祜", "纳西", "水", "仡佬", "锡伯", "毛南", "仫佬", "土", "裕固",
    "保安", "撒拉", "东乡", "达斡尔", "鄂温克", "鄂伦春", "赫哲", "门巴", "珞巴",
    "基诺", "德昂", "阿昌", "普米", "怒", "独龙", "布朗", "京", "高山", "畲",
    "满", "塔吉克", "乌孜别克", "俄罗斯", "塔塔尔",
)

# GeoNames 未收录 / 直辖市没有地级 admin2 编码：人工校准坐标（Open-Meteo
# Geocoding 与 GeoNames 核对后取 4 位小数；北京与组件默认兜底坐标一致）。
CN_COORD_OVERRIDES = {
    "1101": (39.9042, 116.4074),  # 北京
    "1201": (39.0842, 117.2009),  # 天津
    "3101": (31.2304, 121.4737),  # 上海
    "5001": (29.5630, 106.5516),  # 重庆
    "3502": (24.4798, 118.0894),  # 厦门（GeoNames admin2 缺失）
    "4603": (16.8310, 112.3440),  # 三沙（GeoNames 人口门槛未收录）
    # 以下州府在 GeoNames 中没有 PPLA/PPLA2 记录，按州府驻地常用坐标校准
    "2327": (50.4084, 124.1206),  # 大兴安岭（加格达奇）
    "4112": (34.7733, 111.2001),  # 三门峡
    "4115": (32.1470, 114.0913),  # 信阳
    "4211": (30.4537, 114.8723),  # 黄冈
    "5308": (22.7773, 100.9662),  # 普洱
    "5331": (24.4337, 98.5881),   # 德宏（芒市）
    "6322": (36.9558, 100.9000),  # 海北（西海镇）
    "6328": (37.3693, 97.3702),   # 海西（德令哈）
}

# ICU Han-Latin 的多音字/轻声校正：值为带空格的拼音音节。
PINYIN_OVERRIDES = {
    "厦门": "xia men",
    "长沙": "chang sha",
    "长春": "chang chun",
    "长治": "chang zhi",
    "六安": "lu an",
    "蚌埠": "beng bu",
    "亳州": "bo zhou",
    "重庆": "chong qing",
    "朝阳": "chao yang",
    "沈阳": "shen yang",
    "丽水": "li shui",
    "台州": "tai zhou",
    "漯河": "luo he",
    "濮阳": "pu yang",
    "乐山": "le shan",
    "都匀": "du yun",  # 仅作多音字表兜底，当前列表不含县级市
}

# 中国城市的通行英文名（pinyin 之外的惯用拼写）。
EN_OVERRIDES = {
    "呼和浩特": "Hohhot",
    "乌鲁木齐": "Urumqi",
    "拉萨": "Lhasa",
    "哈尔滨": "Harbin",
    "西安": "Xi'an",
    "齐齐哈尔": "Qiqihar",
    "鄂尔多斯": "Ordos",
    "吐鲁番": "Turpan",
    "喀什": "Kashgar",
    "和田": "Hotan",
    "阿克苏": "Aksu",
    "克孜勒苏": "Kizilsu",
    "巴音郭楞": "Bayingolin",
    "博尔塔拉": "Bortala",
    "伊犁": "Ili",
    "阿勒泰": "Altay",
    "兴安": "Hinggan",
    "锡林郭勒": "Xilingol",
    "阿拉善": "Alxa",
    "呼伦贝尔": "Hulunbuir",
    "巴彦淖尔": "Bayannur",
    "乌兰察布": "Ulanqab",
    "延边": "Yanbian",
    "西双版纳": "Xishuangbanna",
    "德宏": "Dehong",
    "怒江": "Nujiang",
    "迪庆": "Diqing",
    "临夏": "Linxia",
    "甘南": "Gannan",
    "海西": "Haixi",
    "玉树": "Yushu",
    "果洛": "Golog",
    "黄南": "Huangnan",
    "海北": "Haibei",
    "阿里": "Ngari",
    "日喀则": "Shigatse",
    "昌都": "Qamdo",
    "林芝": "Nyingchi",
    "山南": "Shannan",
    "那曲": "Nagqu",
    "大兴安岭": "Da Hinggan Ling",
    "黔西南": "Qianxinan",
    "黔东南": "Qiandongnan",
    "黔南": "Qiannan",
    "博尔塔拉蒙古": "Bortala",
    "湘西": "Xiangxi",
    "恩施": "Enshi",
    "阿坝": "Ngawa",
    "甘孜": "Garzê",
    "凉山": "Liangshan",
    "大理": "Dali",
    "红河": "Honghe",
    "文山": "Wenshan",
    "楚雄": "Chuxiong",
    "普洱": "Pu'er",
    "临沧": "Lincang",
    "丽江": "Lijiang",
    "保山": "Baoshan",
    "昭通": "Zhaotong",
    "曲靖": "Qujing",
    "玉溪": "Yuxi",
    "昆明": "Kunming",
}

# 全球主要城市：稳定 ID、中文名、GeoNames 官方英文名（用于匹配坐标），
# 国家代码与候选名。坐标全部来自固定版本的 cities15000，不在脚本里手写。
INTERNATIONAL_CITIES = [
    # 亚太
    ("JP-TYO", "东京", "Tokyo", "JP"),
    ("JP-OSA", "大阪", "Osaka", "JP"),
    ("KR-SEL", "首尔", "Seoul", "KR"),
    ("KR-PUS", "釜山", "Busan", "KR"),
    ("KP-PYO", "平壤", "Pyongyang", "KP"),
    ("MN-ULN", "乌兰巴托", "Ulaanbaatar", "MN"),
    ("SG-SIN", "新加坡", "Singapore", "SG"),
    ("MY-KUL", "吉隆坡", "Kuala Lumpur", "MY"),
    ("TH-BKK", "曼谷", "Bangkok", "TH"),
    ("VN-HAN", "河内", "Hanoi", "VN"),
    ("VN-SGN", "胡志明市", "Ho Chi Minh City", "VN"),
    ("KH-PNH", "金边", "Phnom Penh", "KH"),
    ("MM-RGN", "仰光", "Yangon", "MM"),
    ("ID-JKT", "雅加达", "Jakarta", "ID"),
    ("PH-MNL", "马尼拉", "Manila", "PH"),
    ("IN-DEL", "新德里", "New Delhi", "IN"),
    ("IN-BOM", "孟买", "Mumbai", "IN"),
    ("IN-CCU", "加尔各答", "Kolkata", "IN"),
    ("IN-BLR", "班加罗尔", "Bengaluru", "IN"),
    ("PK-KHI", "卡拉奇", "Karachi", "PK"),
    ("PK-ISB", "伊斯兰堡", "Islamabad", "PK"),
    ("BD-DAC", "达卡", "Dhaka", "BD"),
    ("NP-KTM", "加德满都", "Kathmandu", "NP"),
    ("LK-CMB", "科伦坡", "Colombo", "LK"),
    ("AE-DXB", "迪拜", "Dubai", "AE"),
    ("AE-AUH", "阿布扎比", "Abu Dhabi", "AE"),
    ("SA-RUH", "利雅得", "Riyadh", "SA"),
    ("IR-THR", "德黑兰", "Tehran", "IR"),
    ("TR-IST", "伊斯坦布尔", "Istanbul", "TR"),
    ("TR-ANK", "安卡拉", "Ankara", "TR"),
    ("IL-TLV", "特拉维夫", "Tel Aviv", "IL"),
    ("UZ-TAS", "塔什干", "Tashkent", "UZ"),
    ("KZ-NQZ", "阿斯塔纳", "Astana", "KZ"),
    ("KZ-ALA", "阿拉木图", "Almaty", "KZ"),
    ("TW-TPE", "台北", "Taipei", "TW"),
    ("HK-HKG", "香港", "Hong Kong", "HK"),
    ("MO-MFM", "澳门", "Macau", "MO"),
    # 欧洲
    ("GB-LON", "伦敦", "London", "GB"),
    ("FR-PAR", "巴黎", "Paris", "FR"),
    ("DE-BER", "柏林", "Berlin", "DE"),
    ("DE-MUC", "慕尼黑", "Munich", "DE"),
    ("DE-FRA", "法兰克福", "Frankfurt am Main", "DE"),
    ("IT-ROM", "罗马", "Rome", "IT"),
    ("IT-MIL", "米兰", "Milan", "IT"),
    ("ES-MAD", "马德里", "Madrid", "ES"),
    ("ES-BCN", "巴塞罗那", "Barcelona", "ES"),
    ("PT-LIS", "里斯本", "Lisbon", "PT"),
    ("NL-AMS", "阿姆斯特丹", "Amsterdam", "NL"),
    ("BE-BRU", "布鲁塞尔", "Brussels", "BE"),
    ("AT-VIE", "维也纳", "Vienna", "AT"),
    ("CH-ZRH", "苏黎世", "Zurich", "CH"),
    ("CH-GVA", "日内瓦", "Geneva", "CH"),
    ("SE-STO", "斯德哥尔摩", "Stockholm", "SE"),
    ("NO-OSL", "奥斯陆", "Oslo", "NO"),
    ("DK-CPH", "哥本哈根", "Copenhagen", "DK"),
    ("FI-HEL", "赫尔辛基", "Helsinki", "FI"),
    ("IS-REK", "雷克雅未克", "Reykjavík", "IS"),
    ("IE-DUB", "都柏林", "Dublin", "IE"),
    ("GB-EDI", "爱丁堡", "Edinburgh", "GB"),
    ("PL-WAW", "华沙", "Warsaw", "PL"),
    ("CZ-PRG", "布拉格", "Prague", "CZ"),
    ("HU-BUD", "布达佩斯", "Budapest", "HU"),
    ("GR-ATH", "雅典", "Athens", "GR"),
    ("RU-MOW", "莫斯科", "Moscow", "RU"),
    ("RU-LED", "圣彼得堡", "Saint Petersburg", "RU"),
    ("UA-KBP", "基辅", "Kyiv", "UA"),
    # 美洲
    ("US-NYC", "纽约", "New York City", "US"),
    ("US-LAX", "洛杉矶", "Los Angeles", "US"),
    ("US-CHI", "芝加哥", "Chicago", "US"),
    ("US-SFO", "旧金山", "San Francisco", "US"),
    ("US-SEA", "西雅图", "Seattle", "US"),
    ("US-BOS", "波士顿", "Boston", "US"),
    ("US-WAS", "华盛顿", "Washington, D.C.", "US"),
    ("US-MIA", "迈阿密", "Miami", "US"),
    ("US-HOU", "休斯敦", "Houston", "US"),
    ("US-DFW", "达拉斯", "Dallas", "US"),
    ("CA-YTO", "多伦多", "Toronto", "CA"),
    ("CA-YVR", "温哥华", "Vancouver", "CA"),
    ("CA-YMQ", "蒙特利尔", "Montréal", "CA"),
    ("MX-MEX", "墨西哥城", "Mexico City", "MX"),
    ("BR-SAO", "圣保罗", "São Paulo", "BR"),
    ("BR-RIO", "里约热内卢", "Rio de Janeiro", "BR"),
    ("AR-BUE", "布宜诺斯艾利斯", "Buenos Aires", "AR"),
    ("CL-SCL", "圣地亚哥", "Santiago", "CL"),
    ("PE-LIM", "利马", "Lima", "PE"),
    ("CO-BOG", "波哥大", "Bogotá", "CO"),
    # 大洋洲 / 非洲
    ("AU-SYD", "悉尼", "Sydney", "AU"),
    ("AU-MEL", "墨尔本", "Melbourne", "AU"),
    ("AU-BNE", "布里斯班", "Brisbane", "AU"),
    ("AU-PER", "珀斯", "Perth", "AU"),
    ("NZ-AKL", "奥克兰", "Auckland", "NZ"),
    ("NZ-WLG", "惠灵顿", "Wellington", "NZ"),
    ("EG-CAI", "开罗", "Cairo", "EG"),
    ("EG-ALY", "亚历山大", "Alexandria", "EG"),
    ("KE-NBO", "内罗毕", "Nairobi", "KE"),
    ("ZA-JNB", "约翰内斯堡", "Johannesburg", "ZA"),
    ("ZA-CPT", "开普敦", "Cape Town", "ZA"),
    ("NG-LOS", "拉各斯", "Lagos", "NG"),
    ("MA-CAS", "卡萨布兰卡", "Casablanca", "MA"),
    ("ET-ADD", "亚的斯亚贝巴", "Addis Ababa", "ET"),
    ("TZ-DAR", "达累斯萨拉姆", "Dar es Salaam", "TZ"),
    ("TN-TUN", "突尼斯", "Tunis", "TN"),
]

# 英文候选名补充（GeoNames 的 name 与 curated 英文名可能拼写不同）
EN_ALIASES = {
    "IN-BLR": ["Bangalore"],
    "IN-BOM": ["Bombay"],
    "IN-CCU": ["Calcutta"],
    "RU-LED": ["St.-Petersburg", "Sankt-Peterburg"],
    "UA-KBP": ["Kiev"],
    "US-WAS": ["Washington, D. C.", "Washington, DC"],
    "CA-YMQ": ["Montreal"],
    "KZ-NQZ": ["Nur-Sultan"],
    "MM-RGN": ["Rangoon"],
    "MO-MFM": ["Macao"],
}

ATTRIBUTION_ZH = (
    "天气数据来自 Open-Meteo.com（CC BY 4.0）。地区数据：GeoNames（CC BY 4.0）、"
    "Open-Meteo Geocoding（CC BY 4.0）、Administrative-divisions-of-China（MIT）。"
)
ATTRIBUTION_EN = (
    "Weather data by Open-Meteo.com (CC BY 4.0). Region data: GeoNames (CC BY 4.0), "
    "Open-Meteo Geocoding (CC BY 4.0) and Administrative-divisions-of-China (MIT)."
)


# ---------------------------------------------------------------------------
# 基础工具
# ---------------------------------------------------------------------------


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def log(message: str) -> None:
    print(f"[regions] {message}", flush=True)


def download(url: str, target: Path, expected_sha256: str, no_download: bool) -> Path:
    """下载并校验固定版本；已有正确缓存时直接复用。"""
    if target.exists() and sha256_file(target) == expected_sha256:
        return target
    if no_download:
        raise SystemExit(f"[regions] 缓存缺失或校验失败：{target}（--no-download 禁止联网）")

    target.parent.mkdir(parents=True, exist_ok=True)
    last_error: Exception | None = None
    for attempt in range(1, 4):
        log(f"下载 {url}（第 {attempt}/3 次）")
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "deepin-widget-toolbar-regions/1"})
            with urllib.request.urlopen(request, timeout=120) as response:
                fd, tmp_name = tempfile.mkstemp(prefix=target.name, dir=target.parent)
                with os.fdopen(fd, "wb") as tmp:
                    shutil.copyfileobj(response, tmp)
            tmp_path = Path(tmp_name)
            actual = sha256_file(tmp_path)
            if actual != expected_sha256:
                tmp_path.unlink(missing_ok=True)
                raise SystemExit(
                    f"[regions] 上游数据已变化：{url}\n"
                    f"  期望 sha256 {expected_sha256}\n  实际 sha256 {actual}\n"
                    "  请确认新快照后更新脚本内的版本常量（构建期不会联网）。"
                )
            tmp_path.replace(target)
            return target
        except (urllib.error.URLError, TimeoutError, OSError) as exc:  # 网络错误重试
            last_error = exc
            if attempt < 3:
                time.sleep(2 * attempt)
    raise SystemExit(f"[regions] 下载失败：{url}：{last_error}")


def ensure_geonames(cache_dir: Path, no_download: bool) -> Path:
    archive = download(GEONAMES_URL, cache_dir / "cities15000.zip", GEONAMES_SHA256, no_download)
    text_path = cache_dir / "cities15000.txt"
    if text_path.exists():
        return text_path
    with zipfile.ZipFile(archive) as bundle:
        member = "cities15000.txt"
        info = bundle.getinfo(member)
        fd, tmp_name = tempfile.mkstemp(prefix=member, dir=cache_dir)
        with os.fdopen(fd, "wb") as tmp, bundle.open(info) as source:
            shutil.copyfileobj(source, tmp)
    Path(tmp_name).replace(text_path)
    return text_path


def ensure_modood(cache_dir: Path, no_download: bool) -> tuple[list[dict], list[dict]]:
    data = {}
    for name, expected in MOD00D_FILES.items():
        path = download(f"{MOD00D_BASE}/{name}", cache_dir / name, expected, no_download)
        with path.open(encoding="utf-8") as handle:
            data[name] = json.load(handle)
    return data["cities.json"], data["provinces.json"]


_PINYIN_CACHE: dict[str, list[str]] = {}
_UCCONV: str | None = None


def _uconv_binary() -> str:
    global _UCCONV
    if _UCCONV is not None:
        return _UCCONV
    for candidate in ("/run/host/rootfs/usr/bin/uconv", shutil.which("uconv") or ""):
        if candidate and Path(candidate).exists():
            _UCCONV = candidate
            return candidate
    raise SystemExit("[regions] 无法转写拼音：需要安装 ICU 工具（uconv）")


def _strip_pinyin(raw: str) -> list[str]:
    plain = "".join(
        ch for ch in unicodedata.normalize("NFD", raw) if not unicodedata.combining(ch)
    )
    return [part for part in plain.lower().replace("'", " ").split() if part]


def prime_pinyin(texts: list[str]) -> None:
    """一次性把长文案批量交给 ICU，逐字转写，避免逐条起进程。"""
    pending: list[str] = []
    for text in texts:
        if text in PINYIN_OVERRIDES:
            _PINYIN_CACHE[text] = PINYIN_OVERRIDES[text].split()
        elif text not in _PINYIN_CACHE:
            pending.append(text)
    if not pending:
        return
    chars: list[str] = []
    for text in pending:
        chars.extend(text)
    completed = subprocess.run(
        [_uconv_binary(), "-x", "Han-Latin"],
        input="\n".join(chars),
        capture_output=True,
        text=True,
        timeout=60,
        check=True,
    )
    lines = completed.stdout.strip().split("\n")
    if len(lines) != len(chars):
        # 极端兜底：逐条转写，保持结果正确
        for text in pending:
            syllables: list[str] = []
            for char in text:
                single = subprocess.run(
                    [_uconv_binary(), "-x", "Han-Latin"],
                    input=char,
                    capture_output=True,
                    text=True,
                    timeout=10,
                    check=True,
                )
                syllables.extend(_strip_pinyin(single.stdout.strip()))
            _PINYIN_CACHE[text] = syllables
        return
    cursor = 0
    for text in pending:
        syllables: list[str] = []
        for _char in text:
            syllables.extend(_strip_pinyin(lines[cursor]))
            cursor += 1
        _PINYIN_CACHE[text] = syllables


def pinyin_syllables(text: str) -> list[str]:
    """读取批量转写结果；未预热时退回单条转写。"""
    if text in _PINYIN_CACHE:
        return _PINYIN_CACHE[text]
    prime_pinyin([text])
    return _PINYIN_CACHE[text]


def title_case_english(label: str, syllables: list[str]) -> str:
    if label in EN_OVERRIDES:
        return EN_OVERRIDES[label]
    joined = "".join(syllables)
    return joined[:1].upper() + joined[1:].lower() if joined else label


def short_chinese_label(name: str) -> str:
    """北京市→北京，延边朝鲜族自治州→延边，大兴安岭地区→大兴安岭。"""
    if "自治州" in name:
        base = name.split("自治州", 1)[0]
        # 多民族联合自治州（如“德宏傣族景颇族”）取最靠前的民族名之前的专名
        positions = [
            base.find(ethnic + "族")
            for ethnic in ETHNIC_NAMES
            if base.find(ethnic + "族") > 0
        ]
        if positions:
            base = base[: min(positions)]
        return base
    for suffix in CITY_SUFFIXES:
        if name.endswith(suffix) and len(name) > len(suffix):
            return name[: -len(suffix)]
    return name


def normalize_name(value: str) -> str:
    decomposed = unicodedata.normalize("NFKD", value)
    plain = "".join(ch for ch in decomposed if not unicodedata.combining(ch))
    cleaned = "".join(ch if ch.isalnum() else " " for ch in plain)
    return " ".join(cleaned.lower().split())


def make_keywords(zh: str, en: str, syllables: list[str], extra: list[str] | None = None) -> list[str]:
    keywords: list[str] = [zh, en]
    pinyin_full = "".join(syllables)
    if pinyin_full:
        keywords.append(pinyin_full)
        keywords.append("".join(part[0] for part in syllables if part))
    if en:
        english = en.lower()
        keywords.append(english)
        keywords.append(english.replace("'", "").replace(" ", "").replace(".", ""))
        folded = "".join(
            ch for ch in unicodedata.normalize("NFKD", english) if not unicodedata.combining(ch)
        )
        keywords.append(folded)
        keywords.append(folded.replace("'", "").replace(" ", "").replace(".", ""))
    if extra:
        keywords.extend(extra)
    # 去重并保持插入顺序；过滤空串
    seen = set()
    ordered = []
    for keyword in keywords:
        keyword = keyword.strip()
        if keyword and keyword.lower() not in seen:
            seen.add(keyword.lower())
            ordered.append(keyword)
    return ordered


# ---------------------------------------------------------------------------
# 数据装载
# ---------------------------------------------------------------------------


def load_geonames_rows(text_path: Path) -> list[list[str]]:
    rows = []
    with text_path.open(encoding="utf-8") as handle:
        for line in handle:
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 19:
                continue
            rows.append(parts)
    return rows


def choose_city(rows: list[list[str]]) -> list[str] | None:
    if not rows:
        return None
    preferred = [row for row in rows if row[7] in ("PPLA", "PPLA2")]
    pool = preferred or rows
    return max(pool, key=lambda row: int(row[14] or 0))


def build_chinese_options(cities: list[dict], provinces: list[dict], geonames: list[list[str]]) -> list[dict]:
    by_admin2: dict[str, list[list[str]]] = {}
    for row in geonames:
        if row[8] == "CN" and row[11]:
            by_admin2.setdefault(row[11], []).append(row)

    options = []
    province_name = {province["code"]: province["name"] for province in provinces}

    # 直辖市在 modood 数据里只有“市辖区”伪条目，用省级名称与固定坐标补齐
    for code in ("1101", "1201", "3101", "5001"):
        province_code = code[:2]
        province = province_name.get(province_code)
        if not province:
            raise SystemExit(f"[regions] 缺少直辖市 {province_code} 名称")
        label = short_chinese_label(province)
        latitude, longitude = CN_COORD_OVERRIDES[code]
        syllables = pinyin_syllables(label)
        english = title_case_english(label, syllables)
        options.append(
            {
                "value": f"CN-{province_code}0000",
                "label": label,
                "label[en]": english,
                "country": "CN",
                "keywords": make_keywords(label, english, syllables, extra=[province]),
                "latitude": round(latitude, COORD_DECIMALS),
                "longitude": round(longitude, COORD_DECIMALS),
            }
        )

    for city in cities:
        name = city["name"]
        code = city["code"]
        # 伪条目：市辖区 / 省直辖县级行政区划 / 单独的“县”，没有独立地级中心
        if name in ("市辖区", "县") or "直辖县级" in name:
            continue

        label = short_chinese_label(name)
        if len(label) < 2:
            raise SystemExit(f"[regions] 无法从 {name} 提取短名")

        if code in CN_COORD_OVERRIDES:
            latitude, longitude = CN_COORD_OVERRIDES[code]
        else:
            row = choose_city(by_admin2.get(code, []))
            if row is None:
                raise SystemExit(f"[regions] GeoNames 缺少 {name}（{code}）坐标，请补充覆盖表")
            latitude, longitude = float(row[4]), float(row[5])

        syllables = pinyin_syllables(label)
        english = title_case_english(label, syllables)
        value = f"CN-{code}00"  # 4 位地级代码补足 6 位行政区划代码
        keywords = make_keywords(label, english, syllables, extra=[name, f"CN-{code}"])
        options.append(
            {
                "value": value,
                "label": label,
                "label[en]": english,
                "country": "CN",
                "keywords": keywords,
                "latitude": round(latitude, COORD_DECIMALS),
                "longitude": round(longitude, COORD_DECIMALS),
            }
        )
    options.sort(key=lambda item: item["value"])
    return options


def build_international_options(geonames: list[list[str]]) -> list[dict]:
    index: dict[tuple[str, str], list[list[str]]] = {}
    for row in geonames:
        country = row[8]
        for candidate in (row[1], row[2], *row[3].split(",")):
            normalized = normalize_name(candidate)
            if normalized:
                index.setdefault((country, normalized), []).append(row)

    options = []
    for value, zh, en, country in INTERNATIONAL_CITIES:
        candidates = [en, *EN_ALIASES.get(value, [])]
        rows: list[list[str]] = []
        for candidate in candidates:
            rows.extend(index.get((country, normalize_name(candidate)), []))
        row = choose_city(rows)
        if row is None:
            raise SystemExit(f"[regions] 找不到 {zh} / {en}（{country}）的 GeoNames 坐标")
        if row[8] != country:
            raise SystemExit(f"[regions] {zh} 国家代码不匹配：{row[8]} != {country}")
        syllables = pinyin_syllables(zh)
        keywords = make_keywords(zh, en, syllables, extra=[value.split("-")[1].lower() if "-" in value else ""])
        options.append(
            {
                "value": value,
                "label": zh,
                "label[en]": en,
                "country": country,
                "keywords": keywords,
                "latitude": round(float(row[4]), COORD_DECIMALS),
                "longitude": round(float(row[5]), COORD_DECIMALS),
            }
        )
    options.sort(key=lambda item: item["value"])
    return options


def build_document(chinese: list[dict], international: list[dict]) -> dict:
    auto_option = {
        "value": "auto",
        "label": "自动定位",
        "label[en]": "Automatic",
        "keywords": ["auto", "automatic", "location", "geoclue", "定位", "自动", "当前位置"],
    }
    options = [auto_option, *chinese, *international]
    return {
        "version": 1,
        "metadata": {
            "generatedBy": "panel/tools/generate-regions.py",
            "default": "auto",
            "attribution": {"zh_CN": ATTRIBUTION_ZH, "en": ATTRIBUTION_EN},
            "sources": [
                {
                    "id": "geonames-cities15000",
                    "name": "GeoNames cities15000",
                    "url": GEONAMES_URL,
                    "license": "CC BY 4.0",
                    "licenseUrl": "https://creativecommons.org/licenses/by/4.0/",
                    "snapshot": GEONAMES_SNAPSHOT,
                    "sha256": GEONAMES_SHA256,
                },
                {
                    "id": "open-meteo-geocoding",
                    "name": "Open-Meteo Geocoding",
                    "url": "https://open-meteo.com/en/docs/geocoding-api",
                    "license": "CC BY 4.0",
                    "licenseUrl": "https://creativecommons.org/licenses/by/4.0/",
                    "snapshot": GEONAMES_SNAPSHOT,
                    "note": "仅用于校准直辖市/厦门/三沙等少量坐标，数值见脚本覆盖表",
                },
                {
                    "id": "administrative-divisions-of-china",
                    "name": "Administrative-divisions-of-China",
                    "url": "https://github.com/modood/Administrative-divisions-of-China",
                    "license": "MIT",
                    "licenseUrl": "https://github.com/modood/Administrative-divisions-of-China/blob/master/LICENSE",
                    "snapshot": MOD00D_COMMIT,
                },
            ],
            "counts": {
                "chinese": len(chinese),
                "international": len(international),
                "total": len(options),
            },
            "coordinateDecimals": COORD_DECIMALS,
            "keywords": "中文名、英文名、拼音全拼、拼音首字母与常见别名",
        },
        "options": options,
    }


# ---------------------------------------------------------------------------
# 校验
# ---------------------------------------------------------------------------


def validate_document(document: dict, output: Path | None = None) -> list[str]:
    problems: list[str] = []
    options = document.get("options")
    if not isinstance(options, list) or not options:
        return ["options 缺失或为空"]
    metadata = document.get("metadata")
    if not isinstance(metadata, dict):
        problems.append("metadata 缺失")
        metadata = {}
    sources = metadata.get("sources")
    if not isinstance(sources, list) or not sources:
        problems.append("metadata.sources 缺失")
    else:
        for source in sources:
            if not source.get("license") or not source.get("url"):
                problems.append("来源缺少 license/url")
                break
    if not metadata.get("attribution") or not metadata["attribution"].get("zh_CN"):
        problems.append("metadata.attribution.zh_CN 缺失")

    values: set[str] = set()
    labels: set[str] = set()
    chinese = 0
    international = 0
    for index, option in enumerate(options):
        if not isinstance(option, dict):
            problems.append(f"options[{index}] 不是对象")
            continue
        value = option.get("value")
        label = option.get("label")
        if not isinstance(value, str) or not value:
            problems.append(f"options[{index}] value 为空")
            continue
        if value in values:
            problems.append(f"重复 value：{value}")
        values.add(value)
        if not isinstance(label, str) or not label:
            problems.append(f"{value} label 为空")
        elif label in labels:
            problems.append(f"重复 label：{label}")
        else:
            labels.add(label)
        if not isinstance(option.get("label[en]"), str) or not option["label[en]"]:
            problems.append(f"{value} label[en] 为空")
        keywords = option.get("keywords")
        if not isinstance(keywords, list) or not keywords or not all(isinstance(k, str) and k for k in keywords):
            problems.append(f"{value} keywords 非法")
        if value == "auto":
            continue
        latitude = option.get("latitude")
        longitude = option.get("longitude")
        if not isinstance(latitude, (int, float)) or not isinstance(longitude, (int, float)):
            problems.append(f"{value} 坐标缺失")
        elif not (-90 <= latitude <= 90 and -180 <= longitude <= 180):
            problems.append(f"{value} 坐标越界")
        elif latitude == 0 and longitude == 0:
            problems.append(f"{value} 坐标落在 (0,0)")
        if str(value).startswith("CN-"):
            chinese += 1
        else:
            international += 1

    if chinese < MIN_CHINESE:
        problems.append(f"中国地级市仅 {chinese} 个（要求 ≥{MIN_CHINESE}）")
    if international < MIN_INTERNATIONAL:
        problems.append(f"国际城市仅 {international} 个（要求 ≥{MIN_INTERNATIONAL}）")
    if metadata.get("default") != "auto":
        problems.append("metadata.default 必须为 auto")

    if output is not None:
        if not output.exists():
            problems.append(f"输出文件不存在：{output}")
        else:
            size = output.stat().st_size
            if size >= MAX_OUTPUT_BYTES:
                problems.append(f"输出文件 {size} 字节，超过 1 MiB 限制")
    return problems


def write_document(document: dict, output: Path) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(document, ensure_ascii=False, indent=2) + "\n"
    fd, tmp_name = tempfile.mkstemp(prefix=output.name, dir=output.parent)
    with os.fdopen(fd, "w", encoding="utf-8") as handle:
        handle.write(text)
    Path(tmp_name).replace(output)
    os.chmod(output, 0o644)
    size = output.stat().st_size
    if size >= MAX_OUTPUT_BYTES:
        raise SystemExit(f"[regions] 生成结果 {size} 字节，超过 1 MiB 限制")
    log(f"写入 {output}（{size} 字节，sha256 {sha256_file(output)[:16]}…）")


# ---------------------------------------------------------------------------
# 入口
# ---------------------------------------------------------------------------


def default_cache_dir() -> Path:
    base = os.environ.get("XDG_CACHE_HOME") or str(Path.home() / ".cache")
    return Path(base) / "deepin-widget-toolbar" / "regions"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="生成天气组件地区库 regions.json")
    parser.add_argument("--output", type=Path, default=OUTPUT_DEFAULT, help="输出路径")
    parser.add_argument("--cache-dir", type=Path, default=default_cache_dir(), help="下载缓存目录")
    parser.add_argument("--refresh", action="store_true", help="重新校验/下载上游快照")
    parser.add_argument("--no-download", action="store_true", help="禁止联网，缓存缺失即失败")
    parser.add_argument("--skip-pinyin", action="store_true", help="无 ICU 环境时跳过拼音关键字")
    parser.add_argument("--check", action="store_true", help="只校验现有输出")
    args = parser.parse_args(argv)

    if args.check:
        if not args.output.exists():
            print(f"[regions] 缺少 {args.output}", file=sys.stderr)
            return 1
        document = json.loads(args.output.read_text(encoding="utf-8"))
        problems = validate_document(document, args.output)
        for problem in problems:
            print(f"[regions] 校验失败：{problem}", file=sys.stderr)
        if problems:
            return 1
        counts = document["metadata"]["counts"]
        print(
            f"[regions] OK：中国 {counts['chinese']}，国际 {counts['international']}，"
            f"总计 {counts['total']}，{args.output.stat().st_size} 字节"
        )
        return 0

    if args.skip_pinyin:
        raise SystemExit("[regions] --skip-pinyin 会破坏关键词契约，仅供诊断，不作为产物")

    args.cache_dir.mkdir(parents=True, exist_ok=True)
    if args.refresh:
        for cached in args.cache_dir.glob("cities15000.*"):
            cached.unlink()
        for name in MOD00D_FILES:
            (args.cache_dir / name).unlink(missing_ok=True)

    try:
        geonames_path = ensure_geonames(args.cache_dir, args.no_download)
        cities, _provinces = ensure_modood(args.cache_dir, args.no_download)
    except SystemExit:
        raise
    except Exception as exc:  # noqa: BLE001 - 统一转成可读错误
        raise SystemExit(f"[regions] 准备数据失败：{exc}") from exc

    rows = load_geonames_rows(geonames_path)
    log(f"GeoNames 行数 {len(rows)}，行政区划 {len(cities)} 条")
    province_name = {province["code"]: province["name"] for province in _provinces}
    texts = [short_chinese_label(province_name[code[:2]]) for code in ("1101", "1201", "3101", "5001")]
    texts += [
        short_chinese_label(city["name"])
        for city in cities
        if city["name"] not in ("市辖区", "县") and "直辖县级" not in city["name"]
    ]
    texts += [zh for _value, zh, _en, _country in INTERNATIONAL_CITIES]
    prime_pinyin(texts)
    chinese = build_chinese_options(cities, _provinces, rows)
    international = build_international_options(rows)
    document = build_document(chinese, international)
    problems = validate_document(document)
    if problems:
        for problem in problems:
            print(f"[regions] 校验失败：{problem}", file=sys.stderr)
        return 1
    write_document(document, args.output)
    # 写盘后再按文件实际大小复核一次
    problems = validate_document(document, args.output)
    if problems:
        for problem in problems:
            print(f"[regions] 校验失败：{problem}", file=sys.stderr)
        return 1
    counts = document["metadata"]["counts"]
    log(f"完成：中国 {counts['chinese']}，国际 {counts['international']}，总计 {counts['total']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
