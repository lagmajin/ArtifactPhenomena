# ArtifactPhenomena

映像合成向けの現象シミュレーション集。C++17 / oneTBB。現在は CPU 上の 2D 試作で、単位は画素と計算ステップ。実測値の予測には使えません。

## 実装済み

上から結晶成長（32 フレーム）、インク浸透（100）、反応拡散（250）。暗い背景は見本用です。

![出力例](examples.png)

|CLI 名|モデル|用途・制約|
|---|---|---|
|crystal|六近傍の蒸気拡散と凝固|霜の枝。マスクを 0.5 で二値化。斜め隣接は距離に応じて重みを補正|
|ink|紙の透過率を乱数で変えた濃度拡散|にじみ。乾燥、顔料沈着、縁への毛細管流を含む。水の量は追跡しない|
|reaction|Gray–Scott 反応拡散|斑点と迷路状の模様|
|film|球面の薄膜干渉と膜の合体・破裂|シャボン玉の虹色反射。下記参照|
|arc|ラプラス場による誘電破壊|放電。電極と接地の間の電位を解き、場の強い先端ほど成長する|
|cracks|不均一な媒質中で衝突する成長前線|乾燥ひび割れ。亀裂が応力を解放し、その場を避けて再伝播する|
|rust|抵抗に応じた最短到達時間|腐食。進行後に暗く変色|
|coffee|環状セル間の顔料輸送と沈着|コーヒーリング。輪郭は終盤に後退する近似|
|coil|自由落下と回転する着地点|粘性流体の巻き付き。回転数を指定|
|surface|表面張力差による移流・拡散|マランゴニ流。高さ場と圧力射影で速度を非発散に補正|
|phase|潜熱を含む熱拡散と基板冷却|過冷却液体が凍る前面。核生成は省略し、既存の界面でのみ相が変わる|
|mycelium|栄養を消費する先端の伸長と分岐|菌糸。栄養の拡散と枯渇のみを扱い、菌糸の太さや向きは持たない|
|peel|曲げによる膜の剥離と広がり|塗膜剥離。密着度は乱数場で与え、応力の再計算はしない|
|magnet|磁気圧と表面張力が競合する高さ場|磁性流体。スパイクは不安定性から自発的にできるが、磁場は解かない|
|cavitation|定在音響場中の気泡半径の成長と崩壊|キャビテーション。レイリー・プレセット式を過減衰で近似し、液体の慣性は追わない|
|leidenfrost|蒸気膜の圧力で浮く液滴|ライデンフロスト。上面視で膜と液滴の変形のみを扱い、浮力の3D計算はしない|
|sinter|曲率駆動の相分離と凝縮|焼結。結晶方位や粒界は持たず、孔の粗大化と緻密化のみを扱う|
|granular|微粒子の下方浸透と大粒子の浮上|粒状体偏析。粒径は連続量で表し、個々の粒子や衝突は解かない|
|paper|双調和の曲げと面内圧縮|紙のしわ。メッシュや塑性変形は持たず、高さ場だけで扱う|
|electromigration|電流密度に沿った物質輸送|エレクトロマイグレーション。電位は緩和で解くが、結晶粒界や熱は解かない|
|dendrite|異方性界面成長と潜熱|樹枝状成長。結晶方位は4回対称で固定し、粒界は持たない|
|buckling|双調和の曲げと強い圧縮・密着固定|薄膜の座屈。基板との界面は連続場で近似し、剥離の力学は解かない|
|spiral|興奮性媒体の螺旋波|BZ 反応。抑制因子は1つで、化学種の詳細は解かない|
|sandpile|崩落の連鎖と自己組織化|砂山。摩擦角や粒径は持たず、4粒を超えたセルが1粒ずつ配る|
|liesegang|拡散する前線と経験的な縞間隔則|沈殿環。化学反応は解かず、環の間隔則・幅・強度・揺らぎを時間から直接求める|
|ferro3d|磁場で立てた液面高さ場の斜め3D投影|磁性流体の立体風表示。`magnet` とは別の time-direct モデルで、双極子磁場と六角スパイクを法線陰影・奥行き圧縮・霧で描く。物理は2D 高さ場で3D ボリューム・メッシュ求解ではなく、磁場と自由表面の厳密連成・泡の合体は未計算|
|leidenfrost3d|蒸気膜と球冠液滴の斜め3D投影|ライデンフロスト液滴の立体風表示。`leidenfrost` とは別の time-direct モデルで、漂う液滴・薄い蒸気膜の輪・丸いドームを法線陰影・奥行き圧縮・霧で描く。物理は2D 高さ場の簡易演出で3D ボリューム・浮力・蒸気流の求解ではなく、液滴変形・浮遊オフセット・投影影は省略|
|cavitation3d|定在波音響場の蒸気空洞を斜め3D投影|キャビテーションの立体風表示。`cavitation` とは別の time-direct モデルで、音響駆動位相に同期した複数の腹の膨張・収縮と蒸気の輪を法線陰影・奥行き圧縮・霧で描く。圧力に応じた気泡半径の履歴・Rayleigh-Plesset・個別核生成・崩壊圧力波・3D 求解は省略|
|granular3d|揺れる粒状体の偏析を斜め3D投影|ブラジルナッツ効果の立体風表示。`granular` とは別の time-direct モデルで、細粒の空隙充填・大粒子の浮上傾向を揺れ位相・value noise・球冠の連続高さ場として描く。DEM の個別粒子・衝突・摩擦・履歴移流は求解しない簡易演出|
|peel3d|密着ノイズと剥離 front・カール縁の斜め3D投影|塗膜剥離の立体風表示。`peel` とは別の time-direct モデルで、ゆっくり進む剥離 front・めくれた膜のカール縁・未剥離の膜を高さ場と coverage で描く。応力テンソル再計算・FEM 曲げ・履歴移流・3D 求解は省略|
|sinter3d|粉末 compact の孔・緻密化を斜め3D投影|焼結の立体風表示。`sinter` とは別の time-direct モデルで、有機的な孔 lattice・焼結進行による孔の縮小・わずかな収縮と縁の丸まりを高さ場で描く。Allen-Cahn の厳密求解・結晶方位・粒界・3D ボリュームは省略|
|paper3d|圧縮皺ネットワークの斜め3D投影|紙しわ・座屈の立体風表示。`paper`/`buckling` とは別の time-direct モデルで、異方性 value-noise の尾根と圧縮進行を高さ場で描く。双調和・FEM メッシュ・曲げ速度・履歴応力は求解しない簡易演出|
|dendrite3d|異方性樹枝の斜め3D投影|樹枝状成長の立体風表示。`dendrite` とは別の time-direct モデルで、4回対称の主幹・側枝らしき稜線を異方性 cos 格子・進行 front・value noise で描く。Allen-Cahn/Gibbs-Thomson/潜熱の厳密求解・履歴温度場は省略|
|buckling3d|密着・強圧縮による皺と blister の斜め3D投影|座屈の立体風表示。`buckling` とは別の time-direct モデルで、密着マップ・弱密着域への皺集中・局所的な浮き膨らみを高さ場で描く。FEM メッシュ・履歴曲げ速度・応力テンソル・剥離力学は求解しない簡易演出|
|mycelium3d|栄養駆動の菌糸ネットワークを斜め3D投影|菌糸成長の立体風表示。`mycelium` とは別の time-direct モデルで、栄養 field・分岐尾根・ゆっくりした伸長 front を value noise と連続場で描く。DEM の個別粒子・衝突・摩擦・履歴栄養移流は求解しない簡易演出|
|electromigration3d|導体トレースの void/hillock を斜め3D投影|エレクトロマイグレーションの立体風表示。`electromigration` とは別の time-direct モデルで、電子風の見かけの移流・電流密度集中・上流の void 的陥没と下流の hillock 的盛り上がりを高さ場で描く。応力テンソル・vacancy flux・履歴移流・真の3D導体形状は求解しない簡易演出|
|granulardem|個別円盤の重力・接触・摩擦・振動を陽的積分|2D DEM の映像向け求解。小粒子と大粒子を個別に追跡し、非貫通接触・弱い反発・接線摩擦・周期振動床・質量差による応答を解く。固定サブステップの簡易接触モデルで、厳密な Brazil-nut 則の証明・3D 形状・FEM・長時間安定保証は目的外|
|bucklingmesh|圧縮シートの質点-構造メッシュを陽的/PBD 求解|paper/buckling の深化側。メッシュ頂点・構造/曲げ距離拘束・面内圧縮・片側床/弱密着を位置ベースで積分し、皺・座屈・blister の履歴を描く。grid の高さ場 PDE や投影演出とは別状態。厳密な連続体 FEM 剛性行列・応力テンソル・塑性・剥離力学・真の3D は未|
|peelsim|剥離 front の履歴移流とカールを陽的積分|peel の深化側。bonded/debond 状態と剥離 front の移流、弱密着域の選択的剥離、剥離膜のカール高さを time-stepping で解く。grid の連続 PDE や peel3d の time-direct 演出とは別状態。厳密な応力テンソル再計算・FEM 曲げ・塑性・真の3D は未|
|cavitationrp|気泡半径の Rayleigh–Plesset 履歴と崩壊/反発を積分|cavitation の深化側。R・Rdot 状態・音響駆動・気体圧・粘性/表面張力・崩壊パルスを substep で解く。grid の過減衰近似や cavitation3d の演出とは別状態。厳密 SI RP・崩壊圧力波・核生成・真の3D は未|
|leidenfrostsim|蒸気クッション浮上と液滴変形を離散求解|leidenfrost の深化側。離散液滴の面内ドリフト・蒸気膜ギャップ/浮上・クッション反発・扁平と表面張力復元を time-stepping で解く。grid の連続膜圧場や leidenfrost3d の演出とは別状態。厳密な浮力・蒸気流・連成3D・液滴合体は未|
|electromigrationsim|電子風移流と void/hillock 集積を履歴求解|electromigration の深化側。材料密度の +x 移流・上流枯渇/下流堆積・核成長と応力集中を substep で積分する。grid の電位/flux 連続 PDE や electromigration3d の演出とは別状態。厳密な電位保存則・応力テンソル・熱・粒界・真の3D は未|
|magnetdem|磁化軟質粒子の鎖/クラスタを DEM 的に積分|magnet/ferro の深化側。外部場応答・近傍双極子概形引力・軟接触・壁/減衰を離散粒子で解く。grid の連続磁気圧/高さ PDE や ferro3d の演出とは別状態。厳密な双極子テンソル・マクスウェル/自由表面連成・真の3D は未|
|dendritehist|潜熱・異方性を含む φ/T 凝固履歴を小グリッド連成積分|dendrite/sinter の深化側。独立 φ/T 場・温度拡散・界面異方性・状態図緩和・潜熱フィードバックを frame 再計算する。grid の大規模 Simulation/GPU parity とは別 CPU 専用。厳密 Allen–Cahn/粒界・3D ボリューム・完全熱保存は未|
|myceliumhist|栄養拡散と先端 focus 伸長・分岐を履歴積分|mycelium の深化側。小グリッド栄養/菌糸場・水平繊維拡散・先端のみ成長・分岐 focus・栄養消費を substep で解く。grid の大規模連続 Simulation や mycelium3d の演出とは別 CPU 専用。厳密な栄養保存則・分岐力学・3D ネットワークは未|
|sinterhist|焼結 compact の孔収縮・緻密化を φ 履歴で積分|sinter の深化側。小グリッド固形分場・Allen–Cahn 的界面エネルギー/凝縮バイアス・拡散・孔の平滑化を substep で解く。grid の大規模連続 Simulation や sinter3d の演出とは別 CPU 専用。厳密な粒界・結晶方位・3D ボリューム・完全保存則は未|
|inkhist|毛管移流・繊維濾過・乾燥堆積を小グリッド履歴で積分|ink の深化側。顔料/堆積の独立場・外向き毛管流・濾過・乾燥沈着を substep で解く。grid の大規模連続 Simulation・GPU parity ホストとは別 Model の状態なし CPU 履歴で非接触。厳密な毛管流体・顔料保存則・紙の水分・真の3D は未|

## 実行

このクラウドでは初回に `sh setup.sh` を実行します。Debian 13 amd64 の既存 libtbb.so.12 に合わせたヘッダーを取得し、検証して展開します。一般の Linux では g++、make、Python 3、libtbb-dev を用意して以下を実行します。

```sh
make check
./build/render crystal 100 > build/frost.pam
convert build/frost.pam build/frost.png
```

最後の PNG 変換には ImageMagick が必要です。CLI は 480×270 のストレート RGBA8 を出力します。連番には同じ Simulation を再利用してください。

## 共通のレイヤー API

```cpp
#include "layer.hpp"

artifact::Layer layer("surface", {1920, 1080, 30000.0/1001, 42, 4});
auto pixels = layer.render(12);  // premultiplied RGBA float

// ホストの行パディングを保持する例
std::vector<artifact::RGBA> host(2048 * 1080);
layer.renderInto(12, host.data(), host.size(), 2048, artifact::Alpha::Straight);
```

`artifact::effects` で47種類の識別名を列挙できます。設定は幅、高さ、fps、乱数シード、1フレームの計算回数です。シードと計算回数は対応するモデルだけが使います。FPS は秒数から計算する29種類に適用されます。格子モデルで再生速度を揃えるには fps を倍にする際に計算回数を半分にします。

`renderInto` の容量と行幅の単位は RGBA 画素です。内部で1枚分の出力を確保してからコピーします。フレーム0から始まり、逆方向のシークでは格子計算をやり直します。並列に複数時刻を評価するときは時刻ごとに独立したインスタンスを用意します。個別のパラメーター調整には以下のモデル別 API が使えます。

## ホストへの組み込み（crystal / reaction / ink）

```cpp
#include "phenomena.hpp"
using namespace artifact;
Simulation frost({Effect::Crystal, 1920, 1080, 42, 4, {0.6f,0.9f,1,1}});
auto rgba = frost.render(24);
```

- 引数は種類、幅、高さ、シード、1 フレームの計算回数、色。フレーム 0 が初期状態です。ホスト側で時間をフレーム番号に変換します。
- コンストラクタの第2引数に幅×高さの float 配列（0〜1）を渡すと、文字や図形のアルファを初期分布にできます。成長領域の制限には出力にマスクを掛けます。
- 出力は左上起点、行優先、乗算済み RGBA float。色空間変換はホスト側で行います。
- レイヤーごとにインスタンスを保持し、設定変更時に作り直します。逆方向のシークは初期状態から再計算します。同一インスタンスへの同時呼び出しは不可。4K では配列と戻り値で約 348 MiB を使用します。

## 実装メモ・深化状況

効果ごとの層（grid 連続場／斜め2.5D投影／粒子・履歴求解）、GPU parity の有無、grid 版と `*3d` 投影版・DEM の対応関係、未求解の深化テーマ、新規縦スライスの配線手順は [IMPLEMENTATION.md](IMPLEMENTATION.md) に集約しています。新しい効果や深化に入る前に、同じ現象の既存層がないか、投影の追加ではなく求解の深化が必要かを確認してください。

GPU 化は Vulkan Compute / GLSL から開始しています。crystal、ink、phase、mycelium、peel、magnet、cavitation、leidenfrost、sinter、granular、paper、electromigration、dendrite、buckling、reaction、surface、rust、cracks、film、coffee、coil、arc の1ステップを gpu/*.comp に実装し、CPU 版を比較基準とするパリティテストを gpu/parity.cpp に用意しました。mycelium は閾値分岐で丸め差が増幅するため許容差を 2e-3、非線形クランプを含む場（ink など）は 1e-4、他の滑らかな場は 1e-5 です。厳密一致が原理的に不可能なエフェクト（クランプや閾値を持つもの）は統計パリティを正式採用: 平均アルファ・被覆面積などの統計量を比較し、差が 1% 以内なら合格とします（arc・cracks で実績）。arc は CPU が逐次 SOR で電位を解くため樹が一致せず、不透明度と被覆面積の比（0.5〜2倍）で統計的に比較します。各ステップで読み書きのバッファを交換します。`make gpu-parity` で両カーネルの SPIR-V を生成して実行します（Vulkan のコンピュートデバイスと glslangValidator が必要）。MSYS2 では mingw-w64-ucrt-x86_64-vulkan-loader と vulkan-headers を導入します。残りのエフェクトは未移植です。

## 同一フレームから複数の素材を作る

[lagmajin の計算と観測の分離](https://github.com/lagmajin/rendering-notes/blob/0fbf2ff69ae2ee19a2589f4ea2b546c0de80bd11/physics/shared-field.md)を応用し、状態を進める処理と色を付ける処理を分けています。

```cpp
frost.seek(48);
auto ice = frost.shade({0.4f, 0.8f, 1, 1});
auto matte = frost.shade({1, 1, 1, 1});
```

白マットの各チャンネルは氷のアルファと一致します。shade は呼ぶたびに出力配列を作ります。[再利用コストのノート](https://github.com/lagmajin/rendering-notes/blob/0fbf2ff69ae2ee19a2589f4ea2b546c0de80bd11/image-processing/reuse-cost.md)を踏まえ、色まで同じ素材を複数のレイヤーで使う場合は返り値を共有できます。4K の RGBA float 配列は 1 枚あたり約 127 MiB です。

## シャボン玉の薄膜干渉

![15 フレームの合成例](film.png)

`./build/render film 15 > build/film.pam` で透過素材を出力します。

```cpp
#include "film.hpp"
artifact::Film bubble{1920, 1080};
bubble.fps = 24;
bubble.thicknessNm = 620;
bubble.drainage = 0.12f;
bubble.exposure = 6;
auto layer = bubble.render(48);
```

[フレネル反射のノート](https://github.com/lagmajin/rendering-notes/blob/0fbf2ff69ae2ee19a2589f4ea2b546c0de80bd11/optics/fresnel.md)を参考に、球の手前側の水膜で表裏の反射を干渉させ、偏光2成分の反射率を平均します。RGB は 650、530、460 nm の代表波長で近似。露出補正後の最大チャンネルを合成用アルファとし、乗算済み RGBA で返します。

膜厚は exp(−drainage × 泡の年齢) で減り、下向きに移動する縞を加えます。2つの泡が膜を共有し、間の壁は周期的に破れて合体し、合体後は厚い膜になります。各泡は寿命で破裂して再び生まれます。時間から直接求めるため、前フレームの計算は不要です。球形を仮定し、流体の運動方程式と背景の屈折は解きません。

## 沈殿環（Liesegang）

![Liesegang 環の成長](liesegang.png)

`artifact::Liesegang` は外側電解質の拡散前線と経験的な縞間隔則から環を配置する簡略モデルです。化学反応や沈殿の素過程は解きません。

```cpp
#include "liesegang.hpp"
artifact::Liesegang rings{1920, 1080};
rings.fps = 24;
rings.spacing = .11f;  // 間隔則の係数
rings.speed = .05f;    // 前線の広がり
auto layer = rings.render(120);
```

環の半径は r(n+1) = r(n) × (1 + p) に従い、幅は半径に比例し、強度は外側ほど弱くなります。前線が届くにつれて各環が現れ、ゲルの不均一さで揺らぎ、析出物は環の濃さに応じて錆色から金色に変わります。`drop`、`decay`、`wobble` で見た目を調整できます。

## 動画とアルファ素材

リポジトリ直下で実行します。動画には Bash、FFmpeg（libx264、qtrle、PAM デコーダー）、ffprobe が必要です。一覧には drawtext、xstack と DejaVu Sans を使います。

```bash
make check
make check-movies  # 47種類のMP4とMOV、9分割の一覧を一時生成して検証
bash movie.sh surface 1920 1080 300 60
python3 check_alpha.py surface 1920 1080 300 60
```

- `build/movies/` に各 960×540、30 fps、150 フレームの MP4 と MOV ができます。overview.mp4 は 1920×1080 の一覧で、結晶とインクは中央を拡大します。
- MP4 は背景色を合成した確認用です。MOV は QuickTime Animation のストレート RGBA8 です。ホストではアルファをストレートに指定してください。float 精度を保持する場合は C++ API を直接使います。
- `bash movie.sh 種類 幅 高さ フレーム数 fps 開始フレーム [マスク]`。動画用には偶数の幅・高さを指定します。出力済みファイルは上書きしません。再実行時は既存の出力を別の場所に移してください。
- `./build/render film 0 150 960 540 30` は標準出力に PAM を連続して書きます。単一フレームの形式も利用できます。前記の格子計算18種類（crystal、ink、reaction、surface、phase、mycelium、peel、magnet、cavitation、leidenfrost、sinter、granular、paper、electromigration、dendrite、buckling、spiral、sandpile）では1フレームにつき4ステップ進み、fps を上げると再生時の進行も速くなります。ほかの29種類はフレーム番号を fps で割った秒数で進みます。
- `bash master.sh crystal 1200 60` は 4K の背景付き MP4 を build/masters に出力します。reaction、film、surface にも対応します。格子計算は解像度に応じて画角が変わります。
- 生成動画は Git 管理外です。verify_movies.py は既定の47本を全フレーム復号し、解像度・fps・枚数・縮小画像の変化を調べます。隣接フレーム差分の平均/最大と、完全に同じ画像が続いた最長連続フレーム数も診断表示します（この値は効果ごとの静止を許すため、合否判定には使いません）。MOV ではアルファ平面を検査します。

### 53秒の作品集を再生成

`bash make_showcase.sh` はロゴと10種類を連結した 1920×1080、60 fps の動画を build/movies/showcase.mp4 に出力します。ImageMagick と DejaVu Sans の通常・太字フォントが必要です。出力先を変更する場合は第1引数に同じファイルシステム上の未使用の MP4 パスを指定します。フルHDの再レンダリングと検証には数分以上かかります。

- `make check` は単体テストと CLI のマスク読込・連番・エラー処理を検証します。
- `make stress` は47種類の各300フレームをフルHDで評価し、乗算済みRGBAの範囲とホストの行末を検証します。最終フレームは別のインスタンスで1スレッドの直接シークとも全画素を比較します。動画ファイルは作りません。
- `make check-movies` は一時ディレクトリにだけ低解像度の動画を作ります。9分割一覧の対象は surface、phase、mycelium、peel、magnet、cavitation、leidenfrost、sinter、granular、paper、electromigration、dendrite、buckling、spiral、sandpile、liesegang、ferro3d、leidenfrost3d、cavitation3d、granular3d、peel3d、sinter3d、paper3d、dendrite3d、buckling3d、mycelium3d、electromigration3d、granulardem、bucklingmesh、peelsim、cavitationrp、leidenfrostsim、electromigrationsim、magnetdem、dendritehist、myceliumhist、sinterhist、inkhist を除く9種類です。
- `check_alpha.py` は開始フレーム0の各MOVと同設定で映像を再計算し、両方をストレートRGBA8にそろえて全バイトの SHA-256 を比較します。

生成物を整理するときは [AGENTS.md](AGENTS.md) を参照してください。テストと作品集の中間素材は専用ディレクトリに置き、終了時に自動削除します。個別の書き出しには必要な素材だけを指定してください。

### ロゴ・文字の凍結

ImageMagick で白い輪郭を作る例です。PNG のアルファを使う場合は `convert logo.png -alpha extract -depth 8 build/title.pgm` で置き換えます。マスクの解像度は出力と合わせます。

```bash
convert -size 1920x1080 xc:black -font DejaVu-Sans-Bold -pointsize 230 \
  -gravity center -fill none -stroke white -strokewidth 2 \
  -annotate +0+0 'F R O S T' -depth 8 build/title.pgm
bash movie.sh crystal 1920 1080 180 60 0 build/title.pgm
```

マスクはバイナリ PGM（P5、最大値 255、LF 改行）。crystal、ink、reaction、phase、mycelium、peel、magnet、cavitation、leidenfrost、sinter、granular、paper、electromigration、dendrite、buckling、spiral、sandpile に指定できます。phase と dendrite では固体、mycelium では菌糸、peel では膜、magnet と cavitation では液面や気泡、leidenfrost では液滴、sinter では粉体、granular では大粒子、paper と buckling では膜、spiral と sandpile では活性領域や砂山の初期分布になります。

### 時刻を直接指定するエフェクト

```cpp
#include "growth.hpp"
#include "coffee.hpp"
#include "coil.hpp"
artifact::Growth rust(artifact::Growth::Kind::Rust, 42);
auto oxide = rust.render(1920, 1080, 2.5f);
auto stain = artifact::Coffee{}.render(1920, 1080, 4.f);
auto honey = artifact::Coil{}.render(1920, 1080, 3.f);
```

Growth は初期化時に 960×540 の到達時刻を計算し、描画時に補間します。Kind は Arc、Rust、Cracks の3種類。縦横比 16:9 を想定しています。

Coffee は160個の環状セルの間で色素の質量を移動させます。drySeconds で乾燥時間を指定します。接触線は乾燥の大半で留まり、終盤に最大40%後退します。後退した外側のセルは輸送から外れ、色素が沈着します。移動率は演出用です。

Coil は [流量と断面積のノート](https://github.com/lagmajin/rendering-notes/blob/0fbf2ff69ae2ee19a2589f4ea2b546c0de80bd11/physics/jet-area.md) に沿い、落下速度から断面半径を計算します。flow は流量、speed は初速、gravity は重力加速度、turnsPerSecond は回転数、belt は下地の移動速度です。長さの単位は画像の高さです。直近10秒分を投影します。ベルト速度が堆積速度に比べて遅いときは座屈して巻きが細かく折り畳まれる近似を入れています。流体同士の衝突は計算しません。

### マランゴニ流

`artifact::Surface surface(w,h,seed,substeps,response)` は界面活性剤と2色の色素を別々に運びます。界面活性剤の濃い側で表面張力が下がるとし、隣接セル間の濃度差から表面速度を計算します。response は濃度差への応答（0〜2、既定0.46）です。0 なら拡散だけが働きます。

[積分順序のノート](https://github.com/lagmajin/rendering-notes/blob/0fbf2ff69ae2ee19a2589f4ea2b546c0de80bd11/physics/integration.md)を参考に速度を先に更新し、その速度で保存量を運びます。1ステップで1辺を通る移流係数を0.22以下に制限し、拡散係数0.012と合わせても4辺への流出係数の合計は0.928以下です。外壁での流出はありません。`totals()` は界面活性剤、シアン、金色の順に総量を返します。速度は12回のヤコビ反復による圧力射影で非発散に補正され（還流）、液膜の厚さは収束する流れに応じて更新されます。格子単位の映像用モデルです。
