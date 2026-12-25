# Independent Source model toolchain

sequence `addlayer name` 受控写出：每条最多32层，按大小写不敏感名称解析本地sequence（可前向引用），写出24字节无条件层记录；拒绝缺失/歧义引用及循环。生成profile严格回读、QC恢复和SDK2013转换保留层引用；帧驱动 `blendlayer name start peak tail end [spline] [xfade] [noblend]` 支持有限、有序、位于父sequence最终 `[0,numframes-1]` 内的区间，父sequence至少两帧；写出归一化cycle并恢复可往返帧值，与addlayer共用32层预算并保留交错顺序。全零无flags记录恢复为等价addlayer，不恢复原命令拼写；另支持 `blendlayer name start peak tail end poseparameter parameter [spline] [xfade] [noblend]`：四值为有限、非递减的原始pose单位，可为负数，不按父帧数归一化，不限制在声明pose范围内；允许单帧父sequence，pose必须显式声明（支持前向及大小写不敏感引用），写出/恢复有界pose索引。帧驱动及pose驱动的 `blendlayer ... local` 支持写出层flag `0x1000` 与父sequence flag `0x200`，严格回读要求二者一致，QC恢复及SDK2013转换保留；pose+local组合按Source运行时的local路径保留pose flag，但该组合的pose区间选择语义仍未单独取得引擎资格；不验证local-context运行时执行语义。使用层的工程必须显式提供`$bbox`作为用户声明的组合包围范围，sequence bounds合并该范围与基础采样包围盒；尚不求解或验证组合动画包围盒，也未取得引擎播放资格。

`$root name` 受控编译：全局最后声明生效，按最终骨名大小写不敏感选择每个源均存在的顶层骨，用于walkframe/walkalign、全局运动提取、rotateto与默认根对齐。逆运动仍应用于全部顶层骨；缺失骨、空名称及非顶层骨明确拒绝。恢复烘焙后的采样与显式movement，不推断原$root命令。任意子骨作为运动根及原工具缺名回退尚未实现。

动画处理扩展：$poseparameter支持最多24个显式名称与有限有序范围、wrap/正loop，20字节描述符写读、生成恢复及SDK保留；posecycle可引用参数并保留sequence的0x80标志和cycleposeindex（+184）；未声明参数隐式建立零范围。尚无blend推导。$cmdlist支持定义时解析已实现的有序命令、引用更早列表及嵌套复制（列表128个、合并命令128条），恢复最终采样而不恢复列表组织；条件命令未实现。命名动画共享后续引用的动画参数修改，sequence元数据独立；裁帧后依序执行compress、numframes、noanimation、lineardelta/splinedelta、subtract/presubtract、derivative、weightlist、match。match按参考动画首帧计算inverse(current-first)×reference-first，右乘到每帧局部旋转，只对正权重骨生效，平移保持原值；当前仅引用更早声明并已处理的命名动画。walkframe end LX/LY/LZ [LM]支持平移型分段运动提取：中点估计速度曲线、所有根骨消除运动、movement路径写出及回读；恢复保存去除路径后的最终局部采样及toolchain_movement显式字段（end flags v0 v1 angleDegrees dirXYZ posXYZ），属于实验工具扩展，不是原StudioMDL语法。支持walkframe与loop/startloop组合；walkalign/walkalignto支持更早绝对动画的平移/偏航参考路径；拒绝Delta，提取后可继续有序命令（最终帧范围及路径一致性仍须满足严格writer/回读）；全局X/Y/Z/XR/YR/ZR支持在引擎坐标中将每个根骨通道锁到各自首帧，先于有序命令及fudgeloop；Delta输入拒绝。全局LX/LY/LZ/LZR [LM]支持最终帧测量及motionrollback（默认0.2秒）的提早结束帧，loop时使用末帧；全局轴按引擎坐标处理，loop保留所选平移通道。LZR偏航路径支持中点判向、根骨逆变换及分段旋转累计；X/Y旋转路径和完整运动提取仍缺。fixuploop按有符号平滑曲线分摊首末帧的位置/旋转断点，仅影响正权重骨；rotateto在提取前按根骨位移调整偏航。alignto/alignboneto及align/alignbone支持指定参考帧/目标帧的平移轴对齐，指定骨按世界空间位置/旋转计算；支持XR/YR/ZR与LXR/LYR/LZR轴，三轴XR组合保留原工具特殊分支，奇异轴明确拒绝。counterrotateto pitch yaw roll bone 支持绝对动画显式世界旋转锁定，逐帧通过父骨世界旋转求局部旋转并保持位置；counterrotate bone支持从更早body的兼容绑定世界旋转与声明旋转计算默认目标；缺body或骨架不兼容拒绝。matchblend ref srcframe destframe pre post 支持绝对动画有符号平滑窗口、原工具帧环绕与loop末帧同步，正权重骨执行完整校正，零权重骨跳过；Delta组合拒绝。worldspaceblend ref 支持固定参考首帧的逐骨世界旋转slerp和子骨局部位置posweight混合，根位置保持；worldspaceblendloop ref startframe 支持按源numframes−1周期插值局部姿态后生成世界旋转，支持非负相位及跨周期偏移，源/目标均须至少两帧；世界混合、align和matchblend拒绝Delta参考。loop补帧在命令前，startloop重排及首尾闭合在命令后。Delta以零基准编码并携带POST，bounds按bind与逐骨权重组合；default/named权重支持子骨继承及posweight预缩放（当前仅[0,1]）。sequence支持snap/hidden/autoplay/realtime、fade、activity及legacy80数字/命名事件，生成恢复和SDK2013转换保留最终语义。恢复逐骨权重和独立采样sequence，不恢复原共享声明或命令历史。node/transition/rtransition支持有序命名节点及反向边，$calctransitions逐轮补间接路由，$skiptransition最后删除同一行节点之间的双向路由；最多128节点，实验恢复语法$toolchain_node/$toolchain_route完整保留最终图，不重新推断。多维blend、有条件layers、完整motion extraction、IK、外部includemodel和完整玩家动画仍未实现，非法输入明确拒绝；无原工具/引擎资格。

只读入口：`model-toolchain experimental-inspect-group <model.mdl>`输出同stem VVD/DX90/DX80/SW/裸VTX/PHY/ANI的JSON清单，区分缺失、损坏和已检查；不自动选择或拼接VTX。PC单LOD无fixup几何恢复已分别处理VTX25/27硬件palette组和软件全局骨号组；Phoenix DX90/DX80/SW各自41194三角形集合一致，仍非通用变体资格。支持MDL44/48/49头部识别，VVD4多LOD fixup覆盖/计数、顶点权重与有限值检查，VTX7全部LOD的有界容器/索引检查及MDL48 mesh/LOD索引关联，PHY16头、solid跨度及VPHY多边形头检查，平面属性块的solid索引/质量/阻尼、约束父子/轴限/摩擦校验，IVP树/凸包/三角形/点引用/互逆边有界遍历，属性文本原样保留。物理坐标未转换，也未导出碰撞源。累计64MiB读取预算。结果不代表MDL/VVD重映射、材质替换、PHY碰撞几何或约束语义通过；MDL48 include虚拟路径会列出，但共享模型依赖尚未按游戏根目录解析。伴随文件错误记录为`invalid`；退出0只表示报告生成。

CLI帮助：`--help`按基础/实验命令分组，并列出使用示例、退出码、生成profile与SDK2013输出差别；`help <command>`和`<command> --help`输出一致。子命令帮助包含适用搜索选项、`--`字面参数分隔符及新目录/stdout输出约定。PHY描述明确区分现有物理保留与未实现的新凸包生成，不将内部回读表述为游戏资格。

Bodygroup受控编译：`$bodygroup name { studio file.smd blank }`支持有序studio/blank、多studio、blank首项及纯blank分组（整个工程仍需非空几何和sequence）；保留源依赖与首次缩放/坐标缓存。每组≤32项、所有组共≤128模型（含blank），body base累计乘积限制signed int。生成MDL148模型数组、零几何blank、VTX每选项LOD并贯通生成profile恢复、传统PC48恢复、SDK2013转换及现有PHY保留。单studio默认布局保持原$body字节一致。studio附加参数、flex/附件源合并、完整原工具/引擎语义未验收。

SDK2013实验几何输出：`experimental-export-sdk2013 <generated.mdl> <generated.vvd> <generated.vtx> <new-directory>`仅接受本工具生成profile，验证后将VTX实际重写为传统group25/strip27、取消扩展标记，生成MDL48并统一checksum，发布前PC48读取器完整回读。不是任意CSGO模型改版本号；需先拆出和受控编译。读取三个文件时共享64MiB累计预算；非空或残留偏移的VTX材质替换表明确拒绝，避免静默丢失。CTest `sdk2013-contracts`使用自包含双骨动态加权三角形工程，检查材质/绕序/权重、骨架与动画payload逐字节保留，以及替换表/预算失败无发布。此几何命令只输出三件套，不含PHY或原完整sequence/高级变形，不能用于prop_ragdoll，未获原SDK2013工具或游戏资格。需要现有物理时使用 `experimental-rebuild-physics-sdk2013 <original.mdl> <original.phy> <generated.mdl> <generated.vvd> <generated.vtx> <new-directory>`：先执行既有名称/父级/逆绑定/IVP审计与物理保留，再转传统格式并同步PHY checksum，最终MDL48/PHY联合审计与转换前的结构审计一致后交付四件套。两条物理保留命令的 `physics-report.json` 使用同一结构，保留 `preservedExistingPayloads`、`generatedConvexHulls`、`maxInverseBindError` 和嵌套 `audit`，SDK2013转换不再用裸审计覆盖来源信息；未通过骨架绑定兼容验证会拒绝，不支持任意网格凸包生成，仍需游戏验收。

CSGO显式几何拆出：`experimental-decompile-csgo <mdl> <vvd> <dx90.vtx> <new-directory>`选择MDL49/model148/mesh116、VTX33/35（不依赖0x80标记）、VVD4单LOD无fixup。与本工具生成MDL49 profile分离，不自动猜测。Mika实件112骨/57719三角形，独立逐顶点坐标/法线/UV/权重对照及ASan/UBSan通过；测试`tests/check_csgo_geometry.py <cli> <model-path-without-extension>`需外部实件。仍只恢复部分几何及本地动画采样；CSGO profile现保留bodygroup名称/选项顺序/blank并检查base累乘，恢复cdmaterials（斜杠规范化）及多skin family的texturegroup；基材质按大小写不敏感、斜杠统一及去扩展名比较，具有不同替换列时明确拒绝；单skin也完整检查全部引用。PC与CSGO导出的 `$body` / `$bodygroup` 名称现按Source大小写不敏感规则统一去重，冲突时确定性追加 `_2`、`_3`，防止同名定义使导出QC不可解析。名称池仅登记实际写出的QC符号；PC单模型body未输出的原始bodypart名称不会占用生成名或触发无谓后缀，SMD文件名与引用保持不变。提取报告明确输出 `sequenceSemanticsRecovered:false`、`recompileReady:false` 和 `recompileBlockers`；姿态样本不会写成QC sequence。`localSequences` 仅盘点本MDL的212字节sequence descriptor，列出index/name/原始flags、activityName、declaredEventCount、declaredBlendCount及 `semanticsRecovered:false`，最多4096项，声明blend数量限制在0至1000000，事件数量受下述累计预算约束；activity字符串的零偏移按空名称处理。`blendGrid` 与按y行/x列顺序展平的 `localAnimationIndices` 记录本地动画关联，有内容的网格两维必须为正，零blend的0×0占位网格保留为空关联；全工程累计最多1000000格，owner-relative短整数表有界且索引必须为非负本地动画ID。声明blend数量与网格分别记录，不假定二者相等；`boneWeights` 按本地骨骼序号列出逐骨权重，支持Source共享表的有符号owner-relative偏移，检查完整表范围和有限值，以可往返float32的精度输出，不裁剪原值。`events` 按Source的80字节记录列出原始cycle/event/type/options/name，支持有符号事件ID和JSON转义；全工程最多65536条事件、累计8MiB事件文本，检查完整表跨度、有限cycle、64字节options内终止符及有界事件名。`autolayers` 按24字节记录保留有符号sequence/pose引用、原始flags与start/peak/tail/end，检查完整表跨度、有限区间值和全工程65536层预算；不推断include虚拟重映射、不验证引用或区间执行语义。仅盘点结构与原始数据，不恢复blend/event/activity/autolayer执行语义，也不包含include提供的虚拟sequence，不据此生成QC。报告的 `includedModels` 按Source的owner-relative双字符串记录列出label与原始虚拟path，每项 `resolved:false`，`includeDependenciesResolved:false`；存在依赖时增加对应 `recompileBlockers`，不读取宿主机依赖文件、不生成未经恢复的 `$includemodel`。依赖表/字符串越界或空文件名在发布前拒绝。QC拼接受64MiB预算约束，QC/报告与SMD统一核算工程总输出预算。Mika的skirt为studio/blank而非两份裙子。bodygroup与texturegroup已有上述受控编译闭环；完整恢复工程还可能因缺失sequence、flex、附件等语义无法直接重编译，不能将局部动画样本视作等价sequence。sequence/flex/PHY/材质文件等未恢复，不能声称完整反编译。

受控现有物理恢复：`experimental-rebuild-physics <original.mdl> <original.phy> <rebuilt.mdl> <rebuilt.vvd> <rebuilt.vtx> <new-directory>`。读取碰撞solid/质量/阻尼、三轴约束类型化IR及保留属性块；验证原件完整物理结构、目标生成格式，要求同名骨集合/父级不变且逆绑定矩阵每分量误差≤0.0001。按骨名恢复physicsbone，保留已验证的IVP局部碰撞payload，重写PHY大小/头/属性并统一四件套checksum，输出再次严格审核。不从碰撞网格生成新凸包，不支持坐标或骨架改变，不代表游戏验收；输出model.mdl/vvd/dx90.vtx/phy必须成组部署。Phoenix新包16碰撞体/15约束，独立payload/属性/骨映射/checksum和ASan/UBSan通过。目标 `ctm_fbi_variantf` 的人工修补实验编译副本也已分别生成MDL49与SDK2013 MDL48保留物理包：98骨、16碰撞体、15约束，16份solid payload与原PHY逐字节一致，各包四件套checksum一致，MDL49逆绑定最大误差约0.000015。该结果只验证绑定兼容的既有物理保留，不证明原sequence/IK恢复或引擎可用。原单帧无PHY包仍不支持prop_ragdoll。

物理恢复回归现已注册为`physics-rebuild-contracts`，从仓库Phoenix原件自动拆出→生成单帧工程→编译→恢复PHY→独立逐字节/属性/骨映射/checksum对照，不依赖共享存储临时产物。检查器同时拒绝乱序solid、提前创建约束、非刚体/反射逆绑定矩阵和负质量/可选物理参数。当前仍为现有IVP保留路径。

布娃娃专用检查：`experimental-check-ragdoll <model.mdl> <model.phy>`严格读取PC MDL48/49与显式PHY，检查checksum、完整VPHY碰撞结构、solid名称到MDL骨骼映射、每骨physicsbone及祖先继承、骨架循环、关节重复/循环和单连通树。缺PHY直接失败，不输出成功JSON。该入口是受限结构诊断，不生成PHY、不修复布娃娃，也不保证游戏可运行；不支持的合法多组件物理应明确拒绝。Phoenix原件125骨/16solid/15约束通过，当前单帧实验重编译包仍不能创建prop_ragdoll。

只读几何导出：`experimental-export-phy-local <model.mdl> <model.phy>`先验证整份PHY，再向stdout输出按solid/叶凸包分组的OBJ；坐标保留IVP物理局部单位与轴，不应用骨骼放置，不等价碰撞QC/SMD。校验失败不输出OBJ。七个已有实现域的完整条件见[逐域验收清单](../docs/model-toolchain/STUDIOMDL-SEVEN-DOMAIN-ACCEPTANCE.md)。

核心`compose_delta_pose`支持显式同坐标系基准与增量的全权重pre/post组合，不自动推断基准，尚未接入sequence/IK。`experimental-compose-delta <pre|post> <base-pose.smd> <delta.smd>`将显式单帧基准与pose-only增量SMD全权重组合，完整校验后向stdout输出SMD；输入必须同为引擎局部坐标，不适用于已经逆根旋转的绝对姿态，也不生成QC sequence。外部验收见[基线登记](../docs/model-toolchain/STUDIOMDL-EXTERNAL-BASELINE.md)，当前blocked。

CLI帮助：`model-toolchain --help`、`model-toolchain help [command]`、`model-toolchain <command> --help`。帮助写stdout返回0；参数/未实现能力错误写stderr返回2，执行失败返回1。所有命令参数在读取输入前扫描：`--help`显示帮助，未知选项拒绝，已知StudioMDL选项明确报告未实现；`--`结束选项扫描，其后均作为字面路径（包括以`-`开头的文件名），随后校验位置参数数量。不提供完整原版参数兼容，裸QC/DMX不会触发正式编译。实验导出仍要求新目录；不自动选择VTX变体或恢复PHY。

交付约束：编译、拆模、姿态恢复与报告生成必须由独立 C++17 库和 `model-toolchain` 可执行文件实现，不依赖 Python 运行时，也不通过 CLI 调用 Python 脚本。Python 仅用于测试、格式探针和参考实现；Python 脚本已通过的 Phoenix 功能不计为 C++ CLI 已实现。真实 PC 模型的读取能力须迁入 C++ 并通过对应回归后，才可对外声明支持。

当前具备独立 C++17 核心、host CLI，以及受控 QC/SMD 的实验性模型生成、恢复和资源检查能力；部分路径覆盖骨骼、模型组织、动画和既有物理数据保留。它仍不能完成通用或已获资格的 Source 模型编译/反编译：能力清单登记 48 个 QC 受控子集，94 项参考命令的完整语义验收为 0 项。测试与 Viewer CPU 回读不等于原 StudioMDL 或目标引擎验收。工具链不依赖引擎动态库，尚未接入 Android/Gradle，页面任务按钮未开放。

C++ CLI 已新增显式 PC MDL48/model148 + VVD4 单 LOD 无 fixup + VTX25/27 的部分几何拆出：`model-toolchain experimental-decompile model.mdl model.vvd model.dx90.vtx new-directory`。Phoenix 回归为125骨骼、41194三角形；输出几何 SMD、标注部分恢复的 `model.qc` 和遗漏报告。C++ 路径现支持本地 raw Quaternion48/64、half position、稀疏缺省、分段与专用末帧、Delta零基准采样；Phoenix输出5份动画姿态SMD、305帧。报告逐animdesc记录decoded、Delta坐标空间、遗漏IK数量和失败原因；采样不写作QC sequence。C++现已接入位置/旋转int16 RLE：整数帧1/1块逐块前进、repeat尾、signed通道偏移、bind+scale与Delta零基准、binary32分步乘加；共享缓存限制100万展开样本。合成双通道/绝对绑定/Delta/压缩分段专用末帧及ASan/UBSan通过，Phoenix raw CLI回归保持通过。外部ANI尚未迁入，不恢复Delta基准组合、sequence、IK、Flex、PHY、附件、hitbox、材质文件或原始QC元数据。输出目录必须不存在。

外部ANI姿态导出：`model-toolchain experimental-export-ani model.mdl explicit.ani new-directory`。独立C++读取MDL48绑定骨骼与显式ANI，输出部分姿态SMD和`animation-report.json`，不生成QC sequence。所有raw/RLE读取限制在引用块内，缓存按来源/范围隔离，支持外部零索引及文件偏移零起点。四组真实HL2样本恢复classic 35/774、classic_torso 6/345、fast 5/157、poison 9/346（描述符/帧），合计55/1622；CLI与合成越块RLE测试通过ASan/UBSan。zeroframe加载退化缓存明确遗漏；movement/hierarchy和其他不支持描述符仍跳过。测试侧独立整数帧二进制oracle进一步核对四组真实模型168174个压缩位置/旋转分量（含2472个Delta分量），覆盖binary32分步乘加、section帧索引和根坐标转换；该压缩oracle不覆盖raw quaternion或原引擎运行。新增测试侧`pc_raw_numeric.py`独立读取Phoenix本地payload，以旋转矩阵核对2260次Quaternion64（其中707次Delta）及21365次raw位置采样；发现并修正近欧拉奇异点过早吸附±90°的问题，矩阵分量误差要求小于1e-7。C++合成矩阵oracle另覆盖Quaternion48/64两种宽度与W正负号共20组（identity、近奇异点及一般旋转），并验证非法XYZ平方和拒绝；普通与sanitizer通过。真实样本未覆盖Quaternion48；参考采用已声明的归一化double解码，不构成Source float逐位或目标引擎验收。外部导出同时校验poseToBone与重建绑定矩阵，并按ASCII不区分大小写拒绝重复骨名。报告现在同时保留 movement/local hierarchy/zeroframe 的原始计数与偏移，zeroframe 按 Source 的 signed-short span/count 读取；单缓存样本允许 span=0，多缓存样本要求正 span。姿态导出还检查MDL中的movement固定表（44字节、全部9个浮点分量）、local hierarchy固定表（48字节、骨骼索引及4个有限浮点值），并限制累计表项100万；按骨骼+160处saveframe flags计算zeroframe缓存跨度，检查owner-relative指针及文件范围。hierarchy嵌套压缩通道、缓存数值和运行时语义仍未验证；`experimental-check-ani`保留原块/链结构检查范围，这些元数据检查在姿态导出路径执行。姿态采样仍不执行这些语义，也未完成原引擎数值等价验收。

外部ANI底层检查现由独立C++实现：`model-toolchain experimental-check-ani model.mdl explicit.ani`。仅显式读取这两个文件，不打开MDL内嵌路径；验证MDL48块表、块内记录引用、骨骼链、Delta一致性、指针表及首段RLE，按运行时规则选择section和专用末帧。输出JSON标记`structuralOnly:true`，不代表完整通道采样或外部姿态导出。真实HL2 classic/classic_torso/fast/poison的结构回归及ASan/UBSan通过。

本批review修复压缩旋转通道指向第二张位置指针表的重叠漏洞，并验证公开动画API的骨骼/姿态连续索引。动画报告新增原始`name`、`fps`、`flags`、`looping`、`sampledFrames`，名称限定有界ASCII并执行JSON转义。支持looping与Delta组合标志；不恢复播放/sequence语义。失败动画不输出半份SMD，`sampledFrames`为0。

StudioMDL风格入口：`model-toolchain [options] <file.qc> [output-directory]` 连接当前受控模型生成器，输出仍明确标记为实验性 MDL49/model148，非引擎资格产物。输出目录必须不存在；省略时从相对 `$modelname` 推导 QC 同目录下的输出路径。当前支持 `--content-root <directory>`（最多10个）；未实现的 Source 选项，包括 quiet、warning、报告、平台与 strip 模式，均明确拒绝，不静默忽略。该入口只接受 QC，不实现 DMX 或完整 StudioMDL 参数/编译语义。旧 `experimental-build` 保留。

## Host 构建

```bash
cmake -S model-toolchain -B "$TMPDIR/model-toolchain-build" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$TMPDIR/model-toolchain-build" -j2
ctest --test-dir "$TMPDIR/model-toolchain-build" --output-on-failure
"$TMPDIR/model-toolchain-build/model-toolchain" profile
```

默认自动检测 `ccache` 并通过 CMake 的 C++ compiler launcher 缓存编译（不缓存链接）；未安装时正常编译。可用 `-DMODEL_TOOLCHAIN_CCACHE=OFF` 关闭自动接入，或用 `-DCMAKE_CXX_COMPILER_LAUNCHER=/path/to/launcher` 显式指定其他 launcher（空值表示禁用）。已有显式 launcher 不会被覆盖。用 `ccache --show-stats` 查看命中率；普通与 sanitizer 构建可共用缓存，编译参数会区分缓存项。

可用 Clang/GCC 时添加 `-DMODEL_TOOLCHAIN_SANITIZERS=ON` 启用 ASan/UBSan，构建目录应独立。需要 CMake 3.22+、C++17 与 Python3（测试）。baseline-contracts 测试需要父仓库 `source-engine/`，用于防止参考命令清单漂移。

现有内容：有预算的小端 32 位读写、零填充/对齐、相对偏移回填、大小算术检查；安全 QC lexer、有限 include、最小 QC 依赖检查和 SMD nodes/skeleton/triangles 检查；94 项未实现能力清单；三个自建 QC/SMD 样本与预期及一个负例。CLI 支持 `profile`、`check <file.qc>` 和显式 `experimental-build <file.qc> <new-directory>`；正式 `compile` 请求仍明确失败。实验命令生成 `model.mdl/model.vvd/model.dx90.vtx`，不复制材质，不声明目标引擎可用；输出目录必须不存在，异常时清理本次文件，但无崩溃恢复或原子发布。检查通过只表示源工程检查通过，不表示可以生成或加载模型。

`$staticprop` 当前只设置 Source header flag `0x10`，生成与PC项目恢复可往返，SDK2013保留该位；不实现静态prop骨骼优化或运行时语义。QC94 review首批新增8项头部标志（opaque/mostlyopaque/obsolete/noforcedfade/forcephonemecrossfade/ambientboost/donotcastshadows/casttextureshadows）以及受限`$cd/$pushd/$popd`目录栈；头部标志可编译并恢复QC，opaque优先于mostlyopaque；未知头部位拒绝。新增`$constantdirectionallight`有限[0,1]标量，按Source float32乘255截断写header +376及0x2000标志，重复声明最后生效；生成及支持的PC profile QC恢复量化值，SDK2013保留。256种字节值往返有专项验证，未验收staticprop处理或渲染器行为。`$allowrootlods`与`$minlod`支持[0,255]整数计数共享header +378；按Source声明顺序应用“正的root LOD数小于minlod时抬高到minlod”的规则。生成/PC QC恢复及SDK2013保留，恢复规范化为最终`$allowrootlods`值（0恢复省略）；当前仍是单LOD输出，未实现LOD生成或运行时选择验收。`$checkuv 0to1`对全部输入SMD执行包含端点的归一化UV检查，越界拒绝；bare all-check、overlap、inverse、gutter不支持，校验策略不会写入模型或从QC恢复。完整94项源码台账与执行批次见[QC94计划](../docs/model-toolchain/STUDIOMDL-QC94-REVIEW-PLAN.md)。

原P1受控输入契约：`$modelname/$cdmaterials/$body/$sequence/$include`；sequence 支持同一行的 `fps` 和 `loop`，其余sequence选项、块、`$model/$animation` 明确拒绝。新增受限`$definevariable/$definemacro`预处理（未加引号token替换、显式双反斜线宏续行、共享include定义和展开预算），以及`check/experimental-build --content-root <目录>`重复有序搜索根；无gameinfo/VPK/glob自动搜索。include 路径基于入口 QC 根目录；SMD 基于持久目录栈，默认入口根目录，cd重置栈且只能一次，pushd最多32层、popd栈底不操作；所有路径规范化后不得越界（包括符号链接）。cdmaterials支持同一行多个路径；源引用保存规范化resolvedPath，依赖清单、源校验、去重/总字节预算和文档加载复用同一结果，避免根目录同名文件干扰；显式content roots最多10个，根内映射按顺序首命中，坏首命中不fallback；未提供根时不得越工程边界，依赖边记录最终选择。新增正`$scale`（首次加载缓存）、`$origin/$upaxis`烘焙坐标变换、首匹配`$renamebone`，以及`$eyeposition/$illumposition`无bone三元组、`$bbox/$cbox`头部元数据及QC恢复。新增`$maxeyedeflection`受控[0,180]角度→hdr2余弦字段及逆角度QC恢复；scalar-only hdr2严格拒绝其他表或非有限值。`$hierarchy/$heirarchy`按每帧世界姿态保持重设已有骨骼父级，拒绝未知骨骼/循环；`$insertbone`跟随本仓原源码实际行为（插骨代码被注释），忽略中间骨名，仅重设已有骨骼父级。恢复输出已烘焙层级，不保留原规则。每份输入必须包含规则涉及的骨骼，尚无跨源骨架合并。独立矩阵oracle覆盖六轴×三yaw、先动画后几何、双根、顶点/法线/绑定/逆绑定/动画、首次加载scale及层级恢复。完整搜索栈/附件照明/动画命令组合未实现。单文件 8 MiB、脚本/源文件各累计 32 MiB、128 次脚本读取/128 个源引用、include 深度最多 32。SMD 保留骨骼 ID、帧姿态和每三角形材质，允许无 triangles 的动画源；body 必须有三角形。初版要求每帧包含全部骨骼、从 time 0 严格递增；最多 128 骨骼、5000 帧、80000 三角形、3 权重，显式非零权重列表必须归一。省略 links 或 links=0 使用父骨骼单权重。该子集不代表原版全部 SMD 语义。

`build_document()` 输出独立的 `ModelDocument`（body 几何与 sequence 姿态分开），保留实际 fps/loop；要求 body/sequence 的命名层级一致，暂不执行重定向或 Source 坐标变换。文档内的骨骼 ID、顶点权重和帧姿态已统一为稳定的父先子后编号（同层按名称排序），多个 body 的绑定姿态必须一致；文档保留副本累计最多 100 万顶点、100 万姿态，尚不等于总峰值内存预算。SMD 节点/姿态/顶点记录不得跨行拼接。

`prepare_geometry()` 是独立的 P2 几何准备 API：按材质首次出现顺序组织，按位置/法线/UV/规范权重精确去重，保留接缝；逐三角形生成最多 65536 顶点的 16 位索引块，不拆开三角形。单 body 最多 24 万输入顶点、全工程最多 100 万输入顶点。尚未实施浮点32量化、切线、Source 坐标/UV 变换、硬件骨骼调色板、VTX 拆条和文件写出，因此它不是可序列化的最终 VTX 网格。

`write_vvd4()` 已能将显式 final-space 顶点/切线序列化为单 LOD、无 fixup 的 VVD4 内存字节；它不生成切线或做坐标/UV 变换，也不连接 CLI 编译。输入检查包括骨骼范围、权重归一/重复/float32 下溢、正交单位切线框架与 handedness、数值和字节预算。header 64 字节、顶点 48 字节、切线 16 字节；未使用的 LOD count 按参考最终化逻辑重复 LOD0 数量。

新增 `generate_tangents()`：显式 final-space 输入，保持顶点/索引顺序，按归一化三角形导数累加并正交化；退化 UV 不贡献导数，无有效贡献的顶点生成确定性正交单位切线（实验回退，Source 可能输出零切线）；拒绝退化几何、未引用顶点、相消切线和共享顶点混合镜像朝向（调用者须预先拆分）。这是参考 Source 流程的 double 精度受控实现，不包含 ZBrush 特例，不承诺逐位一致；尚未连接 source-space 网格的全模型坐标转换。生成结果已在测试中连接 VVD 序列化。Phoenix 人工单帧预览在普通及 ASan/UBSan 构建下均完成实验编译与受控回读；41194 三角形顺序/材质/位置/UV一致，按骨名映射权重一致，法线最大分量差1.79e-7。几何SMD回读上限对齐解析器32 MiB，工程总预算仍32 MiB。未完成视觉/目标引擎验收，不代表原sequence恢复。

后续新增 `generate_tangent_mesh()` 自动拆分相反 handedness 的共享顶点：原始编号不动，副本按三角形遇到顺序追加，返回重映射三角形和新→原顶点映射；限制拆分后最多 100 万顶点。`generate_tangents()` 保留严格拒绝行为。回归覆盖确定性、只复制必要接缝、属性/权重保留、预算失败和拆分→VVD。必须先对完整 final-space 材质网格生成/拆分切线，再做 16 位分块；否则分块边界会改变相邻三角形的累加结果。当前 source-space `prepare_geometry()` 的分块仍未与这条链路连接，不得直接逐块生成切线后宣称完整编译。

新增 `prepare_tangent_chunks()` 将完整 final-space 材质网格的 float32 输入量化、镜像拆分、切线生成和 16 位分块串联；分块直接复制最终切线，保留 local→原顶点及 local→完整切线顶点映射。整个三角形迁移到下一块，单块最多 65536 顶点，累计复制最多 100 万顶点。这个计数预算不等于总峰值内存预算。仍未接入 source-space `prepare_geometry()` 或进行全模型转换。

Review 后新增 `quantize_tangent_inputs()`：位置/法线/UV 先舍入为最终 binary32 值，再计算切线与 handedness，避免 double 中合法、写出后合并的边/UV 被漏检。原始输入不变，忽略旧切线，不做归一化、去重、UV 翻转或权重量化；严格底层切线 API 仍保留 double 输入行为。修正非精确单位法线的投影为 `dot(N,S)/dot(N,N)`。坐标和 UV 在 2^24 附近量化坍缩、溢出/NaN、幂等及投影正交回归通过。

VVD writer 校验实际 binary32 法线/切线的长度与正交性，权重同时检查输入与舍入后的总和；不会隐式重归一化或修改权重。新增临界值回归覆盖 double 合法而 float32 超容差的权重与切线框架，以及 `1/3` 权重的直接写出位模式。

新增 `prepare_smd_materials()`，显式选择 `SmdUvPolicy::Preserve/FlipV`，从单 body 的规范骨骼 SMD 文档准备完整材质网格：法线归一化→位置/法线/UV 量化→材质内精确去重→镜像/切线→分块，材质按首次出现排序。来源映射回原 SMD 角点（去重取首次出现），跨材质累计保留顶点副本计数受限。位置/骨骼/权重不作坐标变换（位置会量化），骨架和动画不动；不隐式选择 Source 默认旋转，也不做 `$staticprop`。这是一条明确的绑定空间准备链路，不能称全模型坐标转换完成。

新增 `assemble_vertex_pool()` 将单 body 各材质/块按既有顺序拼接为共享 VVD 顶点池；块保存顶点单位的 firstVertex/count、局部 uint16 索引及双重来源映射，不做跨块去重，不等同 VTX stripgroup。检查局部索引/映射形状、未引用顶点、重复材质及总顶点/索引预算，并调用公共 `validate_vvd4()` 验证完整数值契约，不再分配临时 VVD 字节缓冲。材质准备已提前检查 float32 权重总和，避免准备成功而 writer 才因舍入权重失败。

`validate_vvd4()` 返回字节单位的顶点/切线偏移及总长度，成功路径不分配输出缓冲，writer 也先调用同一验证器。最多三个权重直接比较重复骨骼，无逐顶点集合分配。它验证输入契约，不是独立文件读取器；独立 Python 字节解码仍单独保留。新增精确预算、layout、位置/UV/handedness 非法数值回归。

新增 `prepare_model_stream()`，按 `ModelDocument` body 顺序组织共享顶点流；要求规范骨骼名称/父先子后层级及 frame-0 绑定姿态一致。输出每 body 的全局 firstVertex/count，以及相对 VVD 顶点块/切线块基址的字节偏移（48/16 字节跨度）；各块 firstVertex 仍为 body-relative。跨 body 限制总顶点和索引数，不等于峰值内存预算。不处理动画、默认旋转或最终 MDL bodypart/VTX 结构。

显式hitbox：`$hbox <group> <bone> <min xyz> <max xyz> [name]`按声明时`$scale`缩放骨局部AABB，最终按`$renamebone`首匹配解析骨名；`$hboxset <name>`创建有序组，首个hbox无组时创建default，空组保留。最多32组/每组128盒，legacy set12/box68写读与生成/PC48恢复、SDK2013转换闭环；目标骨及祖先设置hitbox使用标记，坐标在采样前规范化为最终binary32值，角点参与源帧/解码帧采样sequence边界；引号内`$`开头hitbox/set名称可恢复重编译。坏骨、反向/非finite bounds、非零扩展与坏引用拒绝。无自动hitbox生成、骨折叠/realign、插值包络或原工具/引擎资格；CSGO capsule继续明确遗漏。命名动画支持`$animation walk "motion.smd" fps 30 loop`和`$sequence idle walk`，名称大小写无关、须先声明；声明捕获当时scale/origin/upaxis，跨include共享。直接SMD的animation/sequence支持多行花括号fps/loop选项，以及`frame start end`/`frames start end`包含端点的源帧裁剪：先按源范围夹取，再从零编号，反向/空范围或缺失源帧明确拒绝。命名引用另记animation-reference依赖边，保留引用文件/位置及选中源。引用后覆盖选项、多个blend、其他动画处理命令明确拒绝；输出按sequence展开独立动画描述符，恢复为采样sequence，不恢复原声明关系，也不保留未引用声明的MDL动画记录。

`$screenalign bone [sphere|cylinder]` 支持最终现有骨名，省略模式默认sphere，分别设置MDL骨flags `0x08`/`0x10`；重复声明按位累积，两种标记只写目标骨、不传播祖先。生成/支持的PC profile恢复声明，SDK2013保留flags。最多128条；未知模式、缺骨/参数拒绝。折叠骨映射和引擎运行时表现未验收。

`$bonemerge final_bone` 支持现有最终骨架的大小写无关查找，设置 `BONE_USED_BY_BONE_MERGE=0x40000` 并向全部祖先传播；最多128条声明，重复声明幂等，缺骨拒绝。生成/支持的PC工程QC恢复逐骨输出有效标记，SDK2013保留用途位，重编译保持有效标记而不恢复原始声明冗余。源码依据为 `studiomdl.cpp::Cmd_BoneMerge`、`simplify.cpp::TagUsedBones/RemapBones` 的标记与父链传播。未实现导入骨、折叠优化映射及目标引擎资格验收。

普通attachment已接入：`$attachment name final_bone x y z [rotate pitch yaw roll | x_and_z_axes x1 x2 x3 z1 z2 z3 | world_align]`，位置按声明时scale、旋转用角度制，选项依序执行；生成/PC48/CSGO恢复用x/z轴表达骨局部矩阵，并支持SDK2013，≤128个、名称大小写无关唯一。矩阵/骨/祖先usage与保留字段严格检查。`absolute`按声明时默认旋转的逆矩阵重设方向，保留其与rotate/axes的选项顺序；位置不减origin，按最终绑定骨逆矩阵转为局部矩阵。恢复输出等价局部矩阵，不恢复原选项拼写。引号内花括号名称支持往返。`rigid`、骨折叠源映射及外部引擎资格未实现，rigid输入明确拒绝。

共享流现包含跨 body 的 `materials` 表和各 body 与块平行的 `materialIds`；按 body/块首次出现顺序分配 ID，精确同名复用，不做大小写/路径归一化。流中的`defaultSkin`仍为identity family，ID限制在非负signed-short范围（最多32768项）；animated writer现按类型化`$texturegroup`追加完整材质/skin表，不改变mesh/VVD几何。支持一个矩形组、最多256个family、65536个展开表项；按首行材质列进行替换，未参与列保持identity，替换材质按首次出现补入。身份匹配使用斜杠统一、ASCII大小写折叠与去扩展；拒绝基础几何材质身份歧义、重复首行列、不等宽/空/未闭合组与多个组。支持生成profile/PC48恢复、SDK2013转换和已有PHY保留；生成工程QC在每次追加前计入与SMD共享的输出预算。替换skin中未写入几何SMD的材质名允许空格和超过259字节（仍限4096字节及QC可表达字符），只有实际写入SMD的skin0材质检查其较窄语法，不因替换材质名拒绝SDK转换。不解析VMT、不支持原工具相对路径与basename回退匹配，不具备游戏资格。相同材质的多个 chunk 复用 ID，不代表已确定最终 mesh/stripgroup 数量。

各 body 和整体共享流新增 `bindBounds`，按实际 binary32 顶点位置计算轴对齐 min/max，从首个有效顶点初始化，不隐式包含原点。它只是绑定空间几何范围，不替代动画/碰撞/hitbox 或最终 MDL view/hull bounds；参考 writer 将这些字段分别处理。新增全负坐标、平面零厚度、跨 body 合并与 float32 舍入测试。

新增 `validate_model_stream()`，构造共享流后自动调用，也可由后续 writer 在边界调用。复用 VVD 数值校验，重新检查 body/block 连续完整覆盖、48/16 字节偏移、局部索引/未引用顶点、映射长度、材质引用/首次顺序、identity skin 与精确 binary32 包围盒。它检查中间数据一致性，不是独立 MDL/VTX 文件验证器；没有原始文档时不能认证 provenance 值或骨架语义。加入布局篡改、空洞/尾部顶点、偏移混用、索引、材质重排及 bounds 篡改负例。

新增 `plan_meshes()`：先验证共享流，再将每 body 内连续同材质完整块规划为 mesh；每 mesh 最多 65536 顶点（参照 VTX `origMeshVertID` 的 uint16），超出则从下一完整块开启新 mesh。输出 body-relative mesh 起点与 block-to-mesh 顶点偏移，不复制顶点/索引或重排三角形。不是最终 MDL/VTX 写出，不实现硬件骨骼 palette/stripgroup。合并策略不承诺 Source 优化等价；边界合成数据只验证布局。

新增 `plan_palettes()`：调用者显式给定 1–128 骨骼 palette 预算，按 body/mesh/三角形顺序贪心分批，槽位按首次出现分配。单三角形超限拒绝，不删减或重排权重；每个顶点保留 mesh 顶点号、原权重槽位及 palette 槽位。批次内按 mesh 顶点号复用，跨批次允许复制并受总保留副本预算限制。每批次完整列出 slot→global bone，不实现 VTX 状态复用/序列化，不宣称平台硬件预算或 Source 优化等价。

新增 `validate_palette_plan()`，独立于分批生成逻辑逐项反查源流，验证 body/mesh 数量、完整有序三角形覆盖、局部索引、mesh 顶点唯一性、全部原权重槽映射、骨骼槽范围/唯一性、零填充及无闲置顶点/骨骼。接受预算内更细的合法分批，不要求贪心最优；额外源索引暂存最多受已有 100 万索引预算约束。此为中间语义验证，不是独立 VTX 字节 reader。新增映射/索引/顺序/重复骨骼/尾部覆盖篡改负例。

新增 `plan_strips()`：先验证 palette，将批次按顺序组织为非 Flex 的 DX90 三角形列表 strip/stripgroup 中间结构；组顶点超 65536 前拆组，索引重定位为组内元素索引。每个stripgroup首条strip初始化使用的hardwareSlot→globalBone，后续strip优先复用驻留骨骼（不依赖输入palette顺序），先保留本批次需要的驻留槽，再为缺失骨骼分配最低可用槽并重映射顶点引用；仅写新加载槽，未使用槽保留状态供后续复用，跨组重置。渲染语义依据`r_studiodraw.cpp`逐条`LoadBoneMatrix`，不声称与Source分批启发式一致；`maxVertexBones` 取顶点最大权重数，与 palette 总骨骼数区分（参考 `optimize.cpp` shader 分支）。firstIndex/firstVertex 为元素单位，不是文件字节偏移。新增非零起点、精确 65535 索引/下一组、全槽赋值和 blend count 回归。尚未序列化 VTX、设置 flags/topology 或做材质相关优化；中间结果不证明目标硬件接受。

新增 `write_vtx49_groups()`：从已验证 palettes 经 strip 规划写出独立可重定位 group 数据块，固定小端 33-byte group/35-byte strip/9-byte vertex/8-byte bone state，非 Flex HW flags=0x82、trilist=1、空 topology。未用 boneID 写 255；strip 元素起点与状态表 owner-relative 字节偏移分别编码。限制累计输出字节，精确预算/短一字节拒绝和 Python struct 独立解码覆盖双 strip 非零 owner。不是完整 VTX，缺 file/body/model/LOD/mesh 层级与 checksum，尚未接 CLI 或引擎。

新增实验性 `write_vtx7()`：写出完整 v7 容器层级 file/body/model/LOD/mesh/group，每 body 一个 model、单 LOD、空材质替换表，采用 v49 mesh/group flags 和局部块重定位。checksum 由调用者显式提供；header cache hint=32、maxBonesPerVert=3、maxBonesPerTri=min(9,paletteLimit)，不承诺平台最优或接受性。完整容器总字节预算独立检查；源 group、strip 规划和最终缓冲的同时驻留尚无聚合峰值预算。多 body/mesh/group、65535 索引、跨组归零、精确预算与独立 Python 完整层级解码通过。MDL 尚未实现，不能生成合格三文件组，CLI 编译继续禁用。

新增 fixture 专用独立 VVD/VTX 联合解码：双 body 双骨样本检查 checksum、VTX 原 mesh 顶点号、VVD 全局顶点和权重槽、硬件槽→全局骨骼，包含 checksum/偏移/权重骨骼/截断变异拒绝。body/mesh 顶点基址来自已知 fixture，尚无 MDL 可提供真实关联，不是通用三文件验证器。

新增 `write_mdl49_body_block()`：局部 bodypart/model/mesh 表，每 body 一个 model，显式 16/156/116 字节分支布局，零运行时指针，负 mesh→model 相对偏移、全局 mesh ID、单 LOD 各 count 槽、外部 48/16 字节偏移。拒绝 model>=65536 顶点和超过 63 字节的名称，不截断。当前 body 名用于局部 model 标签，radius/center 为零占位，不能发布为最终 MDL。参考分支 serializedstudioptr 为 8 字节，使 model=156，区别于 Viewer 的 legacy 148；尚未接 Viewer 或完整 header/bones/sequence/material writer。双 body 独立字节解码及预算/名称负例通过。

实验DX90工程读取额外核对每条strip的`numBones`与实际索引顶点的最大权重数一致（Source shader路径语义，不是palette不同骨骼总数）。字段被低报或高报时拒绝恢复且不发布输出目录；不据此声明支持DX80 fixed-function strip。读取器还验证单LOD材质替换列表位于完整表头之外且具有完整8字节范围，并要求列表为空、偏移为零；非空替换表尚无恢复实现，会明确拒绝，避免静默丢失材质替换。硬件参数限定在当前profile的strip骨骼1–128、triangle骨骼1–9且不超过strip上限、vertex权重1–3；实际palette槽、strip混合数、顶点权重及每个三角形不同骨骼数均不得超过对应header上限。上限无需恰好等于观测最大值。VVD恢复前逐顶点验证原始法线/切线的有限性、单位长度、正交与±1手性，沿用writer的binary32容差；允许正手性的零切线。损坏切线明确失败，避免被SMD恢复后的重新生成掩盖；不声明保留原切线或无损切线往返。MDL mesh的8个`numLODVertexes`槽必须全部等于当前mesh顶点数，与单LOD writer/VVD契约一致；不一致时明确拒绝，避免忽略`Studio_SetRootLOD`实际使用的顶点计数表。这是生成profile一致性校验，不代表支持多LOD恢复或生成。所有model（含blank选项）的VTX基础LOD `switchPoint`必须是有限零值（接受负零）；非零或非有限值明确拒绝，避免恢复时丢弃运行时使用的LOD切换配置。

新增 `write_mdl49_material_block()`：64-byte texture records、owner-relative NUL 结尾名称、单 identity int16 Skin；返回局部 texture/skin offsets 和 counts，供未来 header 重定位。严格保留现有材质顺序，清零 flags/运行时指针/保留槽，名称非空且≤4096字节并拒绝内嵌NUL。独立 decoder 验证双材质、Skin及整块嵌入后名称偏移仍正确。暂不含 cdtexture 目录表/texture groups，也不是完整 MDL。

新增 `write_mdl49_directory_block()`：显式 blockFileOffset，目录项使用 MDL 文件起点相对 signed32 偏移，返回表文件位置和目录数。4-byte 对齐、≤128项、每项≤4096字节、拒绝NUL及文件范围/预算越界；保留空目录、顺序和精确字节。移动块必须重新构建目录偏移。独立 decoder 验证非零文件基址；尚未与完整 MDL header 或路径搜索策略接通。

新增 `prepare_bind_pose()`：输入空间内的局部 quaternion（xyzw、Rz*Ry*Rx radians）、父子 boneToPose 和刚性逆 poseToBone，显式 row-major 3x4/column-vector 契约。要求≤128骨、dense parent-first、唯一有效名称和time0完整姿态；输入及累计矩阵必须在有限binary32范围。组合轴旋转的显式基向量、逆变换、层级/NaN/累计平移越界负例通过。仍是double数学准备，不含默认旋转/缩放/realignment/骨骼折叠/最终空间变换、binary32矩阵精度验收或骨骼记录序列化。

新增 `write_mdl49_bind_bones()`：216-byte局部记录、owner-relative骨名/surface字符串、parent/controllers、局部pos/quat/rot和poseToBone。flags/contents/surface由调用者显式提供；bind-only compression scales=0、alignment identity、physics/controllers=-1、无procedure。独立Python decoder验证实际binary32四元数/矩阵、父子位置反变换及字符串；该fixture误差检查不是通用量化精度验收。输入空间未转换，不含动画压缩/属性推导或完整MDL。

骨骼writer review修正：写出quaternion按单位qAlignment对齐半球（w<0整体翻转），新增w<0回归。新增 `write_mdl49_bone_name_table()`，ASCII不区分大小写排序的原骨骼byte IDs、尾4对齐；拒绝非ASCII和case-fold重名，骨架本身不重排。测试覆盖排序/大小写冲突/非ASCII/精确预算；该局部profile不承诺locale或Unicode比较兼容，尚未接header。

新增 `derive_lod0_bone_usage()`：先验证bind skeleton及完整model stream，从实际正权重标记BONE_USED_BY_VERTEX_LOD0=0x400，逆序向祖先传播，返回独立flags数组，不修改属性。回归覆盖child-only祖先传播、unused骨保持零、序列化flags和非法索引/NaN/零权重/流偏移拒绝。模型流不携带骨名，骨架ID来源一致仍为调用者前提；不推导attachment/hitbox/animation flags，不做骨骼折叠。

新增 `prepare_bind_model()`：从同一ModelDocument构建stream、LOD0使用位、骨骼记录和名称查找表；调用者提供零flags的contents/surface属性，实际flags由权重推导。复用多body canonical hierarchy及bind容差1e-6检查；骨骼记录与查找表共享输出预算（不含stream/峰值内存）。结果可变，修改后需重新验证；无坐标转换、无完整MDL。双body关联/骨名及bind差异拒绝/flags拒绝/精确预算与不足预算测试通过。

Review后新增 `validate_prepared_bind_model()`：验证当前stream，重新推导usage，并逐字节比较由显式source/properties确定的boneBytes及名称表，合计预算先检查。篡改usage/flags/名称表、截断、非法流、source bind和surface属性变化均拒绝。该检查复用writer，只证明局部一致性，不是独立解码或stream几何/来源认证；不比较stream与原始document几何。

新增真实参考组独立检查 `check_reference_models.py`：显式fixture profile而非自动版本推断，Mika MDL49/model148/VTX33+35，Phoenix MDL48/model148/VTX25+27，两者mesh flags均0。检查MDL长度/checksum、body/model/mesh关联、VVD字节起点、实际mesh顶点ID、权重槽范围和索引/strip跨度；覆盖checksum/偏移/截断变异。Mika共42391顶点8mesh，Phoenix共30635顶点6mesh。Review后补齐VTX body/model/mesh数组跨度检查，并按strip顺序更新硬件palette（含解除槽），逐个实际索引反查硬件槽→VVD权重骨骼；新增合法范围内错误骨骼映射变异拒绝。尚未验证ANI/PHY或引擎加载；样本不是本工具编译golden。本分支156-byte model writer与样本148布局仍需独立profile处理。

HL2新增fixture专用 `check_hl2_lods.py`：五组VVD的6/7 LOD计数、fixup完整无重叠覆盖、逐LOD保留数量、顶点数值/权重及companion checksum检查。读取权重允许1e-6边界误差、总和1e-4；不放宽writer契约。Fast的DX90 VTX为空，明确记录无法全组验证；MDL44、VTX各LOD、ANI/PHY尚未解码。该测试不代表LOD编译实现。

新增HL2 MDL48→ANI span fixture检查：Classic16、Torso3、Fast5、Poison3外部块，核对名称元数据、表跨度、block0、区间连续及文件尾，加入截断/名称/计数/偏移/区间变异。416字节前缀只是这四个样本的观测，内容仍opaque，不视为通用ANI header；不按MDL路径打开文件，不解码动画描述/section/压缩数据，不认证ANI内容与MDL语义匹配。

ANI后续关联检查覆盖108条100-byte animdesc（105 direct/3 sectioned），按runtime规则检查实际使用section及独立最后一帧，共122个外部引用。验证baseptr、名称终止、fps/frames、section表、块号与block-relative index最低4-byte header跨度；block0始终相对animdesc（含index0）；不接受recompile-required block=-1。新增direct/section末帧块号及索引/表偏移变异。仍不解码mstudioanim链、压缩通道或IK/zeroframe，不认证动画内容语义。

ANI链结构后续：122个引用遍历mstudioanim骨链，检查骨ID唯一/范围、255空动画sentinel、flags冲突/未知位、nextoffset、raw payload及压缩通道首RLE段跨度与valid/total。合成负例覆盖越界骨、非法flags/next、sentinel与RLE损坏。Review补拒绝通道指回固定payload、nextoffset进入固定payload及链尾伪空sentinel；255空sentinel仅接受链起点。仅首RLE段，不遍历完整帧覆盖、不解码pose；尚未完整验证变长RLE与后续记录重叠或内容语义。

新增 `write_mdl49_bind_container()` 将同一PreparedBindModel的骨骼/名称表/body/material/Skin/directories拼到408-byte header，显式本地model156/mesh116/bone216 profile，重定位header与文件相对目录偏移，检查总输出budget/signed32。独立fixture reader验证header→块关联及错误偏移，C++验证exact budget/元数据/改坏骨块。仍是零sequence/animation、零hull/view元数据、无hdr2的实验性bind容器；checksum由调用方显式给定，尚未做参考snapshot/finalization，不是可加载编译产物。预算不含中间分配峰值。

容器review补充：独立decoder扩为双body/双material，检查第二body VVD偏移144/48、mesh材质/meshID、156-byte model跨度及运行时字段、116-byte mesh尾零、identity Skin和嵌套偏移变异。C++补空directory表头及小于408-byte预算提前拒绝。未改变实验性输出边界。

新增 `write_experimental_bind_group` 同一复验bind数据生成MDL/VVD/VTX，显式checksum一致，三个返回字节数组共享总输出budget（不含峰值内存），不写磁盘。MDL驱动独立fixture检查双body/material→mesh→VTX index/hardware palette→VVD骨骼，第二body外部48/16字节偏移不再用预设基址；checksum/偏移损坏负例与exact总预算通过。仍为零动画model156实验组，非编译产物；source ID关联为调用方前提，复验不认证stream几何来源。

三文件组review：paletteLimit在构建输出前检查；独立reader补VVD canonical64/48/16区块布局和8级count一致、骨表/model/mesh及VTX声明数组完整跨度、strip blend范围，添加VVD区块/骨数/group数组与state表偏移损坏负例。预算扣减依赖writer上限保证，无下溢路径；仍非通用reader。

最新bind容器补入合成 `__bind`：100-byte animdesc（baseptr回文件0、30fps/1frame/local100偏移→255空骨链）及212-byte seqdesc（1×1 blend→anim0、无pose参数、ACT_INVALID、全骨weight1）。目录位置随记录重建，独立fixture decoder检查引用和损坏偏移，预算包含新增记录。上文“零动画/sequence”为早期状态，当前有一条合成bind记录；仍不编译源动画，sequence bounds/hull/view仍零，无hdr2/坐标转换/checksum最终化或引擎验收。

最新源动画进展：`rotate_document_z90` 对网格/normal与根bind/sequence姿态协调+Z90（子local不变、UV不变）；`encode_animation` 六通道RLE，rotation表在position前，连续0起帧、binary32 scale/int16量化；共享scale不足拒绝。`write_animation_block`跨clip共享scale、100/212描述表、1×1 animID、loop/fps/lastframe及0.2淡变，owner-relative数据与file-relative baseptr。`write_experimental_animated_group` 使用FlipV一次、可选协调旋转、写骨scale并生成三文件组，源帧蒙皮AABB写sequence。旧合成bind数据目前保留为不可达padding。bounds仅离散源帧，非插值/量化误差包络或collision/view；无压缩等价/长骨span分节/IK/movement/engine资格。300帧独立decoder完整遍历两段RLE并验证旋转后的root运动。10轮实现/review后普通全套46项通过，5项新路径ASan/UBSan通过。

最新 profile/独立读取进展：显式 `MdlModelProfile::{Local156,Legacy148}`，不由 MDL 版本猜布局；实验命令使用 Legacy148、+Z90 和单次 FlipV。直接调用已有 Viewer CPU reader 验证生成网格、骨骼与源动画，发现并修复 seqdesc weightlistindex 从错误 +148 改为 +156（+148 为 numautolayers）。新增本地 checksum 最终化：快照清零 length/checksum/mesh IDs，运行固定32位参考算法，向三文件写同一值；该快照顺序不声明原工具逐位一致。失败不修改原组，重复最终化稳定。所有 clip 的 bounds 工作量合计限1000万 vertex-frames；bounds 向外舍入 binary32，但仍不覆盖插值/量化误差包络。普通全套48项和相关7项ASan/UBSan通过；Viewer CPU读取不代表GL/设备或引擎验收。

第21–30轮新增 `decode_animation`：严格读取本工具dense六通道RLE，完整帧覆盖、共享scale/binary32运算、布局/next/尾部/截断检查；不是通用MDL/ANI reader。sequence bounds合并源帧和解码后帧，双采样总计≤1000万vertex-frames，仍未包络插值或引擎float矩阵蒙皮误差。Viewer CPU交叉读取扩至300帧、根XYZ平移与子骨XYZ旋转逐帧核对。新增`write_smd`：规范父先子后骨架、帧姿态、三角形材质与显式权重的限额文本输出，不改坐标/UV，拒绝不可表示名称与大小写冲突；300帧编码→解码→SMD→parser往返通过。这是内部数据导出API，尚无完整MDL→QC/SMD拆模入口。普通全套49项/相关7项ASan+UBSan通过。

测试共 49 项，含混合权重反查、共享顶点复用、palette 分批、单三角形超限、顺序与副本预算；含同材质块合并、材质/body 分隔、65536 顶点与 65535 寻址、下一块迁移及非法流拒绝；含跨 body 复用、分块复用、首次顺序、重复运行稳定性、大小写区分和 default skin 映射；包含双 body 实际 VVD 字节定位、块内相对偏移、共享预算、骨架/绑定姿态差异拒绝；包含多块/多材质共享池、顶点单位偏移与 VVD 字节位置、畸形索引/映射及数值拒绝；包含 QC/SMD 文档→材质准备→VVD、显式 V 翻转/handedness、法线归一化、材质顺序、来源映射和跨材质预算；包含切线跨分块保持不变、镜像 remap、实际索引 65535、越界分块和累计复制预算，以及独立 Python struct 解码 VVD 字节；另有真实 65535 索引边界、分块、UV/法线/权重接缝、骨骼映射与绑定姿态回归。尚无完整 QC AST、取消、完整 MDL writer 或工程编译；已有实验性完整 VTX 容器，不能将其与独立 VVD 序列化标记为三文件闭环。

- [格式与运行基线](spec/SOURCE49-BASELINE.md)
- [业务分析](../docs/model-toolchain/STUDIOMDL-BUSINESS-AND-ALIGNMENT.md)
- [重写实施计划](../docs/model-toolchain/STUDIOMDL-REWRITE-PLAN.md)

新增小端 u16、有限 float32 写入和固定32位 Source checksum 快照算法（含偏移8读取当前累加器的时序）；checksum 输入必须是原版计算时刻的快照，不能直接传最终 MDL 来判断一致性。手算与独立内存更新模拟已覆盖，但尚无原工具 golden。

P0 尚未完成：完整 MDL 布局、VTX 硬件路径、checksum 原工具对照和可运行参考编译器/目标引擎仍需建立验证证据。host 测试不构成 Source 兼容性验收。

第31–40轮：实验动画组默认 hull 使用第一条 sequence 的源/解码采样范围，view bounds 保持零（无 `$bbox/$cbox` 或 PHY）；radius/mesh center 保持参考写出路径的零值。新增 `group_read.h` 受限 MDL49 Legacy148/VVD4/VTX7 几何与基础动画回读 API，显式限制单 LOD、无 fixup、group33/strip35 trilist、规范密集六通道链，拒绝 Flex/IK/Attachment/Hitbox/controllers/include/hdr2 等结构。输出保持最终坐标/UV；再生成前调用方必须明确处理 writer 的 FlipV，不能再次默认旋转。300帧生成→回读→再生成测试覆盖离散姿态误差，仍非通用反编译或引擎验收，无 QC 重建/对外拆模命令。输入总计≤64MiB、输出跨全部 body 合计≤1000000展开角点/1000000姿态；重复索引与别名 group 仍逐次计费，角点超限有明确诊断，该限制不是峰值内存预算。

第41轮 review：基础动画回读进一步拒绝事件表、transition/nextseq、活动修饰、局部层级、section/zeroframe 等未恢复字段（同时检查计数与偏移），只接受 writer 的默认 fade、空 activity 名称及匹配帧数的 lastframe，避免静默丢弃动画语义。对应字段突变和原300帧回归已覆盖。

第42轮 review：几何回读新增跨表累计≤1000000 mesh/group/strip/state表项、≤8MiB字符串扫描、≤32MiB展开三角形材质文本预算；即使偏移重复引用同一输入区域也累计计费。2050个texture共享4096字节名称的紧凑损坏样本验证工作预算拒绝路径；普通与ASan/UBSan回归通过。这些预算不等同于完整峰值内存约束。

第43–50轮：新增受控生成组的 PC QC/SMD 工程导出，逆转默认+Z90与FlipV一次，输出 `model.qc`、`body_N.smd`、`animation_N.smd`，保留名称、材质目录、fps/loop；支持空 `$cdmaterials ""`。默认总文本预算32MiB、单SMD8MiB。固定输出文件名不取自输入路径。模型级`$surfaceprop`、受控`$contents`词项以及`$jointsurfaceprop`/`$jointcontents`骨骼覆盖可往返；`$jointcontents`使用Source父骨继承、重复声明后值覆盖，限grate/ladder/solid/monster/notsolid，未知骨与位拒绝。其他无法表达的骨骼属性及header flags明确拒绝。`$contents`限定grate/ladder/solid/monster/notsolid，按Source add/remove掩码语义处理，未知词和未知MDL contents位拒绝。双body/双sequence、59.94二进制单精度fps、空目录及300帧回读回归覆盖；非原编译器/PC工具验收。

```bash
model-toolchain experimental-decompile model.mdl model.vvd model.dx90.vtx new-project
```

该host命令仅支持本工具受控Legacy148生成格式，显式读取三个输入（合计≤64MiB），独占创建新目录，写出后用frontend重新检查；失败清理已知输出，已有目录不覆盖。没有原子发布/崩溃恢复，也不提取VMT/VTF。普通PC模型、MDL48、稀疏/外部ANI、其他VTX布局、Flex/LOD/PHY和高级QC仍未完整实现。正式通用compile/decompile及Android入口继续禁用。

第51–53轮 review：回读核对Euler导出的quaternion（接受q/-q）、poseToBone、identity alignment和physics=-1，拒绝不一致的绑定信息，避免拆出后改变蒙皮。PC工程SMD材质改用参考 `v1support.cpp:Grab_Triangles` 的原始整行名称，不再输出内部quoted材质语法；目前拒绝空白/注释/保留end、≥260字节及参考会跳过的null.bmp/null.tga/debug/debugempty。内部 `write_smd` 默认quoted模式保留。普通50/50、相关ASan/UBSan4/4通过；仍未获得原PC工具执行验收。

第54轮：真实Phoenix的基础几何可通过独立host脚本拆出：

```bash
python3 model-toolchain/tools/extract_pc_geometry.py \
  tm_phoenix.mdl tm_phoenix.vvd tm_phoenix.dx90.vtx new-directory
```

明确profile为MDL48/model148/VTX25/27、VVD单LOD无fixup；输出每个body/model的PC原始材质行SMD，以及列明缺失数据的 `extraction-report.json`。当前导出skin0/LOD0、逆默认Z90/FlipV，保留VVD权重；Phoenix回归为125骨/41194三角形/123582展开顶点。不会导出动画、PHY、Flex、其他skin和VMT/VTF，也不生成可声称等价的QC。对于PC MDL中保留的倒置hitbox边界，QC工程导出会明确失败，因为当前受控编译器拒绝倒置bounds；不会发布不可重编译的部分工程。第55–57轮review已沿骨骼层级重建逆矩阵并核对poseToBone（相对容差1e-4），核对Euler/quaternion及VTX调色板/VVD权重；仍待PC编译器验收。第61–63轮已将SMD改为逐行分词（保留当前行token），SMD文件≤32MiB、行≤64KiB、累计≤500万token、≤64万pose，QC仍≤8MiB/30万token，工程源文件累计32MiB。完整Phoenix SMD已通过frontend工程读取回归；这不等于PC重编译或引擎验收。SMD暂明确拒绝block comment，支持行注释。脚本可追加 `--validate-with /absolute/path/to/model-toolchain`，在临时目录检查完整几何，通过后才发布，并在报告记录本次实际验证。临时bind sequence仅用于检查，不发布为恢复动画。第64–65轮增加验证器缺失时不发布回归；报告增加有界动画描述/分段block引用和include模型清单，Phoenix为5个animdesc（3个sectioned）和2个include，均显式decoded=false。第66–68轮新增两个本地单帧raw pose采样（Quaternion48/64与half position，稀疏骨骼缺省bind），输出animation_0.smd/animation_2.smd；报告显式记录各遗漏4条IK rule，不恢复sequence语义，不输出等价QC。第71–80轮增加绝对本地sectioned raw姿态：Phoenix @ragdoll/@reference各101帧，正确选择专用last-frame段；逐骨骼quaternion→Euler→quaternion检查旋转等价。第81–90轮支持raw Delta采样：Phoenix共5/5本地animdesc、305帧，可输出a_proportions的101帧引擎局部Delta；零默认值、不混入bind、不做绝对根Z90，报告标明delta/coordinateSpace/采样帧数与文件类别。Delta不进入普通sequence验证，不表示完成base-pose组合或QC delta语义。第81–90轮的独立int16 RLE原语曾误将1/1块视为常量尾，第101–110轮已按整数帧ExtractAnimValue纠正为逐块前进（双采样重载的入口保护不适用于此路径）；第91–100轮接入本地位置/旋转RLE通道，支持无分段多帧与section-local采样、绝对bind+scale和Delta零基准，乘法/加法分别binary32舍入；共享通道缓存限制100万展开样本。合成多帧/Delta/非法通道指针回归通过；raw/压缩混合冲突标志明确拒绝。第101–110轮还修正普通尾段的展开范围，避免读取专用末帧已移出的样本；通道偏移按signed short读取并拒绝负值。增加连续1/1、压缩分段/专用末帧、负偏移和重复调用状态清理回归；报告decodeDiagnostic说明外部块、元数据或编码拒绝原因。外部ANI、movement/hierarchy/zeroframe与sequence/IK仍不支持。raw姿态采样不恢复sequence/IK。增加分段长度/外部块/末帧/pose与逐帧文本预算回归。合成identity Quaternion64/half position/逆Z90及重叠chain回归通过，完整几何+两姿态frontend普通检查通过；完整sanitizer执行超时/无退出状态，不能算通过。此脚本不是正式通用反编译入口；已有目录拒绝覆盖，非原子发布。
