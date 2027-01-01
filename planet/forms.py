"""政体の一覧と、政体ごとの違い。番号はほかのモジュールもここから読む。"""
import numpy as np

FORMS = ["首長国", "王国", "帝国", "共和国", "神権国", "汗国", "公国", "侯国", "教皇領", "連邦", "合衆国", "連合王国"]
CHIEF, KING, EMPIRE, REPUBLIC, THEO, KHAN, DUCHY, MARCH, PAPAL, FED, USA, UNITED = range(12)
ELECTED = (REPUBLIC, THEO, PAPAL, FED, USA)              # 治める人を選ぶ政体。君主の家がなく、婚姻もしない
ROYAL = (KING, DUCHY, MARCH, UNITED)                     # 王とそれに近い君主の国
LEAGUE = (FED, USA)                                      # 州の集まった国
#                首長  王国  帝国  共和  神権  汗国  公国  侯国  教皇  連邦  合衆  連合王
F_ATT = np.array([0.8, 1.0, 1.1, 0.9, 0.8, 1.35, 0.95, 0.9, 0.5, 0.85, 1.0, 1.0])        # 攻める力
F_DEF = np.array([1.0, 1.0, 1.0, 1.2, 1.1, 0.85, 1.05, 1.1, 1.2, 1.2, 1.15, 1.05])       # 守る力
F_REACH = np.array([0.6, 1.0, 1.2, 0.8, 1.0, 1.4, 0.9, 0.8, 0.8, 1.1, 1.2, 1.1])         # 治められる距離
F_TAX = np.array([0.7, 1.0, 1.05, 1.1, 1.0, 0.6, 1.0, 1.0, 1.0, 0.95, 1.05, 1.0])        # 税の取り分
TITLES = (5, 14)                                         # 公国を名のれる広さ、王国を名のれる広さ（マス。約6万km2、約17万km2）


def crown_of(n):
    """広さ n の、君主のいる国の政体。"""
    return KING if n >= TITLES[1] else DUCHY if n >= TITLES[0] else MARCH
