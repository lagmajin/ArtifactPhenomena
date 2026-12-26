# 実装メモ：層別対応・深化状況・配線手順

二重実装を避けるための記録。最終更新は `inkhist`（毛管/堆積履歴）まで。
網羅カタログは [README.md](README.md) の「実装済み」表、時系列は `git log`、各モデルの設計意図と省略した物理は各 `*.hpp` の先頭コメントを参照。
文献・数値検証・実験との比較を3DCGへつなぐ研究方針は [RESEARCH.md](RESEARCH.md) を参照。

## 1. 層の境界（新規・深化の前に確認）

同じ現象に複数の実装があるものがある。これらは意図的に別層であり、投影版をもう1個足しても物理の深化にはならない。

- **G: grid 連続場求解** — `phenomena.hpp` の `Effect` / `Simulation` / `Cell`。1フレームにつき4ステップ前後する状態を持つ。`Layer` の `Model::Grid`（`surface` だけ独立 `Surface` クラスだが格子圧力射影ソルバで進行は同じ）。GPU parity は `gpu/parity.cpp` と各 `gpu/*.comp`、専用ホスト（`*_parity.cpp`）で検証する。
- **T: grid 外の独立 time-direct / 解析・前線モデル** — `film`, `coil`, `coffee`, `liesegang`, Growth 系（`arc`, `rust`, `cracks`）。状態を持つものと時間から直接評価するものが混在。専用 parity ホストを持つものがある。
- **X: 斜め2.5D投影 `*3d`（簡易演出・非求解）** — 独立 `*3d.hpp` の `render(frame) const`。双極子・音響・栄養・皺などの傾向を value-noise/高さ場/投影で描くだけで、応力・履歴・粒子・3D ボリュームは解かない。grid 版の立体風表示。Layer では一時オブジェクト・frame 方式。
- **D: 履歴・粒子・メッシュの本格求解** — `granular_dem.hpp` の `granulardem` が最初の例。粒子などの状態を陽的 time-stepping で進めるが、`render(frame)` が seed から初期化して frame まで再計算することで状態なし・逆シーク可の純関数インターフェースを保つ。CPU 専用で GPU parity は未対応でもよい。

新しい題材に入るときは、まず下の対応表で同じ現象の既存層を探し、(a) grid 連続場を強化するか、(b) 投影演出を足すか、(c) DEM/FEM/Ode 履歴などの別状態系として深化させるかを決める。**(b) が既にある現象にさらに投影を重ねても二重実装に近い**。深化は (c) の別求解層として、grid/投影とは別ファイル・別 Model で作る。

## 2. 全47効果の対応表

parity 列: `GPU✓` = Vulkan 実機で CPU 参照との parity 合格済み（`gpu_parity` または専用ホスト）。`投影✓` = 投影 time-direct 専用 parity ホストで合格。`—` = parity 未実施 / GPU 未対応。

| CLI | 層 | 求解・状態 | parity | 対応・メモ |
|---|---|---|---|---|
| crystal | G | 六近傍の蒸気拡散・凝固 | GPU✓ | マスク二値化、斜め隣接重み |
| reaction | G | Gray–Scott 反応拡散 | GPU✓ | spiral/sandpile と同じ gpu_parity ホスト |
| ink | G | 濃度拡散・乾燥・顔料沈着 | GPU✓ | 非線形クランプで統計 parity の先例 |
| surface | T/G 格子 | マランゴニ流・圧力射影・液膜 | GPU✓ surface_parity | `Model::Surface`、12 ヤコブ反復で非発散 |
| phase | G | 潜熱・熱拡散・基板冷却 | GPU✓ | 核生成は省略、既存界面のみ相変化 |
| mycelium | G | 先端伸長・分岐・栄養消費 | GPU✓ | 閾値分岐で許容差 2e-3 級 |
| peel | G | 膜の剥離・密着ノイズ・前線 | GPU✓ | 応力テンソル再計算・FEM 曲げは未 |
| magnet | G | 磁気圧・表面張力・スパイク | GPU✓ | 厳密磁場・自由表面連成ではない |
| cavitation | G | 気泡半径・過減衰 RP 近似 | GPU✓ | 液体慣性・半径履歴・崩壊波は近似 |
| leidenfrost | G | 蒸気膜圧力・液滴 | GPU✓ | 浮力・蒸気流・3D 変形は未 |
| sinter | G | 曲率駆動相分離・緻密化 | GPU✓ | 結晶方位・粒界・Allen–Cahn 履歴は未 |
| granular | G | 微粒子浸透・大粒子浮上を連続場で | GPU✓ | 個々の粒子・衝突・摩擦は解かない |
| paper | G | 双調和曲げ・面内圧縮の高さ場 | GPU✓ | メッシュ・塑性・FEM ではない |
| electromigration | G | 電流密度・物質輸送・電位緩和 | GPU✓ | 応力・vacancy flux・熱・粒界は未 |
| dendrite | G | 異方性界面成長・潜熱 | GPU✓ | 方位4回対称固定、3D/粒界は未 |
| buckling | G | 双調和曲げ・強圧縮・密着 | GPU✓ | 剥離力学・FEM メッシュは未 |
| spiral | G | 興奮性媒体・BZ 螺旋波 | GPU✓ | `gpu_parity` 登録（`9166255`） |
| sandpile | G | Abelian 崩落則・自己組織化 | GPU✓ | `gpu_parity` 登録（`0c815d5`） |
| arc | Growth | ラプラス場・誘電破壊 | GPU✓ arc_parity | SOR 逐次電位で統計 parity（arc/cracks 方針） |
| cracks | Growth | 成長前線・応力解放的亀裂 | GPU✓ growth_parity | rust と同じホストで引数違い |
| rust | Growth | 抵抗場・最短到達・腐食 | GPU✓ growth_parity | — |
| film | T | 球面薄膜干渉・合体・破裂 | GPU✓ film_parity | time-direct 専用ホストの雛形 |
| coil | T | 自由落下・回転着地点・巻き | GPU✓ coil_parity | 流体同士の衝突は解かない |
| coffee | T | 環状セル顔料輸送・沈着 | GPU✓ coffee_parity | 160 bins、CPU は double プロファイル |
| liesegang | T | 拡散前線・経験的間隔則 | GPU✓ liesegang_parity | time-direct 専用ホスト、平均 alpha 統計 parity（`d5e6416`） |
| ferro3d | X | magnet の斜め投影・双極子+六角演出 | — | 磁場/自由表面の厳密連成・3D ボリュームは未 |
| leidenfrost3d | X | leidenfrost の投影・蒸気膜/球冠 | — | 浮力・蒸気流・真の変形は未 |
| cavitation3d | X | cavitation の投影・定在波音響演出 | — | RP 履歴・核生成・崩壊圧力波は未 |
| granular3d | X | granular の投影・空隙充填/浮上の連続高さ場 | — | DEM 粒子・衝突・摩擦・履歴移流は未（演出） |
| peel3d | X | peel の投影・剥離 front/カール縁 | — | 応力テンソル・FEM 曲げ・履歴移流は未 |
| sinter3d | X | sinter の投影・孔/緻密化 | — | Allen–Cahn・粒界・3D ボリュームは未 |
| paper3d | X | paper/buckling の投影・異方性皺 | — | 双調和/FEM/曲げ速度/履歴応力は未 |
| dendrite3d | X | dendrite の投影・4回対称稜線 | — | Allen–Cahn/Gibbs–Thomson/潜熱履歴は未 |
| buckling3d | X | buckling の投影・密着/blister | 投影✓ `8ae90b3` | 投影 parity 第1号。FEM/応力/剥離力学は未 |
| mycelium3d | X | mycelium の投影・栄養/分岐 front | 投影✓ `1926320` | max 1.26e-5・1e-4 超 0。DEM/履歴栄養移流は未 |
| electromigration3d | X | electromigration の投影・void/hillock | 投影✓ `9dd752d` | max 4.57e-5・0。応力/vacancy flux/真3D は未 |
| granulardem | D | 大小円盤の重力・非貫通接触・反発・摩擦・振動床を陽的積分 | —（CPU 専用） | DEM 深化第1号 `fc8bd32`。固定サブステップ・簡易接触。3D DEM/厳密 Brazil-nut/長時間安定は将来 |
| bucklingmesh | D | メッシュ頂点の構造/曲げ距離拘束・圧縮 rest・床/密着を PBD 的に陽的積分 | —（CPU 専用） | paper/buckling の深化。grid 高さ場 PDE・投影とは別状態。厳密 FEM 行列・応力テンソル・塑性・剥離・真3D は未 |
| peelsim | D | bonded/debond 状態・剥離 front 移流・カール高さを履歴積分 | —（CPU 専用） | peel の深化。grid 連続 PDE・peel3d 演出とは別状態。応力テンソル・FEM 曲げ・塑性・真3D は未 |
| cavitationrp | D | R/Rdot・音響駆動・気体圧・粘性/表面張力・崩壊/反発パルスを ODE 履歴積分 | —（CPU 専用） | cavitation の深化。grid 過減衰・cavitation3d 演出とは別状態。厳密 SI RP・圧力波・核生成・3D は未 |
| leidenfrostsim | D | 離散液滴の蒸気クッション浮上・ドリフト・扁平復元を履歴積分 | —（CPU 専用） | leidenfrost の深化。grid 連続膜圧・leidenfrost3d 演出とは別状態。浮力/蒸気流/連成3D/合体は未 |
| electromigrationsim | D | 材料 upwind 移流・void/hillock 集積・応力集中を履歴積分 | —（CPU 専用） | electromigration の深化。grid 電位/flux・3d 演出とは別状態。保存則/応力テンソル/熱/粒界/3D は未 |
| magnetdem | D | 磁化軟質粒子の外部場応答・近傍鎖引力・軟接触を DEM 積分 | —（CPU 専用） | magnet/ferro の深化。grid 連続磁気圧・ferro3d 演出とは別状態。厳密双極子/連成/3D は未 |
| dendritehist | D | 小グリッド φ/T 連成・温度拡散・異方性・潜熱を履歴積分 | —（CPU 専用） | dendrite/sinter の深化。grid 大規模場/GPU parity とは別状態。厳密 Allen–Cahn/粒界/3D/完全熱保存は未 |
| myceliumhist | D | 栄養拡散・先端 focus 伸長/分岐・消費を履歴積分 | —（CPU 専用） | mycelium の深化。grid 連続場・mycelium3d 演出とは別状態。保存則/分岐力学/3D は未 |
| sinterhist | D | 小グリッド φ 場の Allen–Cahn 的緩和・孔収縮・緻密化を履歴積分 | —（CPU 専用） | sinter の深化。grid 連続場・sinter3d 演出とは別状態。粒界/方位/3D/完全保存は未 |
| inkhist | D | 小グリッド顔料/堆積場・外向き毛管移流・濾過・乾燥沈着を履歴積分 | —（CPU 専用） | ink の深化。grid 連続場/GPU parity とは別状態・非接触の簡易 CPU 履歴。厳密な毛管流・保存則・紙水分・3D は未 |

## 3. 同じ現象の複数層（対応関係）

- **granular（3層）**: `granular`（G 連続場、衝突なし）／ `granular3d`（X 投影演出）／ `granulardem`（D 粒子求解）。投影と DEM は別物。DEM を入れたので granular 系にさらに投影を重ねる必要は薄い。
- **magnet/ferro**: `magnet`（G）／ `ferro3d`（X）。未追跡の `ferro.hpp` は `ferro3d` へ発展した初期重複試作で、どこからも include されていない。削除はユーザー確認待ちで、メモ作成時点ではまだ残す。
- **grid ↔ 投影 の対**: cavitation/`cavitation3d`、leidenfrost/`leidenfrost3d`、sinter/`sinter3d`、peel/`peel3d`、paper・buckling/`paper3d`・`buckling3d`、dendrite/`dendrite3d`、mycelium/`mycelium3d`、electromigration/`electromigration3d`。投影版は全て「立体風の time-direct 演出」であり、grid 版の物理を履歴求解しているわけではない。
- **ink（G + D）**: `ink`（G 連続場・GPU parity 済みの毛管/濾過/堆積）／ `inkhist`（D 小グリッド履歴）。inkhist は grid 連続場や GPU parity ホストの小グリッド再実装ではなく、状態なし再計算と斜め投影を持つ別 CPU 履歴層として追加。grid/parity には非接触で、厳密な毛管流体・顔料保存則・紙水分・真の3D は未。

## 4. 深化ロードマップ（投影ではなく本格求解側）

- [x] granular: DEM 個別粒子・接触・摩擦・振動（`granulardem` / `fc8bd32`）。簡易版。
- [ ] paper/buckling: FEM/三角形メッシュ・曲げエネルギー・塑性・応力テンソル。（簡易な質点-構造 PBD 求解は `bucklingmesh` で着手。厳密 FEM・応力・塑性は引き続き未）
- [ ] peel: 応力テンソル再計算・FEM 曲げ・剥離 front の履歴移流。（front 移流・カールの簡易履歴求解は `peelsim` で着手。応力テンソル・厳密 FEM 曲げ・塑性は引き続き未）
- [ ] cavitation: Rayleigh–Plesset の液体慣性・半径履歴・崩壊圧力波・核生成。（慣性・気体圧・崩壊/反発を含む正規化 RP 履歴は `cavitationrp` で着手。厳密 SI・圧力波・核生成・3D は引き続き未）
- [ ] leidenfrost: 浮力・蒸気流・液滴変形の連成 / 3D。（蒸気クッション浮上・変形の簡易離散求解は `leidenfrostsim` で着手。厳密な蒸気流・連成3D・合体は引き続き未）
- [ ] sinter/dendrite: Allen–Cahn/Gibbs–Thomson/潜熱・結晶方位・粒界の履歴場、3D ボリューム。（凝固 φ/T・潜熱は `dendritehist`、焼結 φ 緩和・孔収縮は `sinterhist` で簡易履歴に着手。厳密な Allen–Cahn/粒界・完全熱/物質保存・3D は引き続き未）
- [ ] electromigration: 応力テンソル・vacancy flux・熱・結晶粒界。（電子風移流・void/hillock 集積・応力集中の簡易履歴は `electromigrationsim` で着手。厳密な保存則・応力テンソル・熱・粒界は引き続き未）
- [ ] magnet/ferro: 厳密磁場と自由表面の連成。（外部場応答・鎖/クラスタの簡易離散 DEM は `magnetdem` で着手。厳密双極子/マクスウェル・自由表面連成・3D は引き続き未）
- [ ] 全般: 真の3Dボリューム / メッシュ求解。

深化は新規状態系（粒子・ODE 履歴・FEM メッシュ・3D）として、grid/投影とは別ファイル・別 `Model` で作り、`render(frame)` の再計算でシーク可能性と Layer の一時オブジェクト方式を保つと既存配線に載せやすい（`granular_dem.hpp` が先例）。

## 5. 新規縦スライスの配線・検証チェックリスト

time-direct / 独立 hpp を1効果追加するとき（`*3d`、`granulardem` とも同じ流れ）:

1. `xxx.hpp` 新規: `render(int frame) const`、RGBA premultiplied、幅高さ・frame 検証、状態なしなら seed/fps から再計算。
2. `layer.hpp`: include、`effects[]` 名、`Model` enum、constructor 分岐、render case の5箇所。
3. `render.cpp`: usage 文字列に CLI 名を追加。
4. `Makefile`: `build/%` のヘッダ依存。GPU parity を足す場合は `gpu-parity` の依存・実行行・`build/xxx_parity` ルール、`gpu/xxx.comp` と `gpu/xxx_parity.cpp`。
5. `movie.sh`: 背景色グループ。
6. `test_movies.sh` と `verify_movies.py`: 効果リスト。
7. `README.md`: 実装済み表・効果数・秒数グループ数・MP4/verify/stress 数・9分割除外リスト。
8. 検証: `g++ -std=c++17 -O3 -Wall -Wextra -pedantic` で `test.cpp`/`render.cpp`、`build/test.exe`（全効果の testLayer）、`render.exe <name> 0 3 64 36 30` と crystal の smoke、`python test_cli.py`。GPU parity は `glslangValidator` と parity ホスト実行、平均 alpha 統計 parity は README 方針（1% 以内）。
9. コミット: メッセージを `build/` の一時ファイルに書き `git commit -F`、末尾に `Co-authored-by: CommandCodeBot <noreply@commandcode.ai>`。`ferro.hpp` と `.commandcode/` は add しない。プッシュ後 `git status -sb` と `git log --oneline` で同期を確認。

## 6. 記録の場所

- 網羅カタログと制約: [README.md](README.md) の「実装済み」表。
- 各モデルの設計意図・省略した物理: 各 `*.hpp` 先頭のコメント。
- 時系列の実装・parity 記録: `git log --oneline`。
- 生成物・検証ファイルの扱い: [AGENTS.md](AGENTS.md)。
- GPU parity の基準と既存 comp/ホスト: `Makefile` の `gpu-parity`、`gpu/parity.cpp`、`gpu/*_parity.cpp`、[README.md](README.md) の GPU 化セクション。
