# source49-baseline-v1：P0 格式与验收基线

状态：草案，部分布局已由仓库头文件核对；不是已冻结的完整 writer 规格。

## 范围与限制

首版候选：little-endian MDL49 + VVD4 + DX90 VTX7，单 Body/Model/Mesh/材质、单 LOD、根骨绑定姿态与 idle 序列，然后双骨权重。最多 128 骨、每顶点 3 权重；这是保守策略，不是目标分支上限证明。`studio.h` 同时存在 MAXSTUDIOBONES=512 与 MAXSTUDIOBONEBITS=7，VVD 骨索引为 char，必须继续审计消费端及符号处理。

不写 PHY/ANI，不做 Flex、IK、LOD、include、骨骼折叠或完整 staticprop。未知指令必须拒绝；capabilities.json 当前所有指令均为 unimplemented。受控前端已支持 modelname/body/cdmaterials/sequence（fps/loop）及 include；仅解析与检查，不代表编译支持。

## 已核对的基础布局

所有整数固定宽度；禁止直接 memcpy 宿主 C++ 结构。字段偏移均为字节，数字除特别标注外为 32 位。每个相对引用必须记录 owner，不可统一当文件基址。

| 结构 | 布局 | 基准 |
|---|---|---|
| MDL 前缀 | 0 IDST，4 version=49，8 checksum，12 name[64]，76 length | `public/studio.h::studiohdr_t`；完整 header 及引用表待补 |
| VVD header（64 字节） | 0 IDSV，4 version=4，8 checksum，12 numLODs，16 numLODVertexes[8]，48 numFixups，52 fixupTableStart，56 vertexDataStart，60 tangentDataStart | `studio.h::vertexFileHeader_t`；offset 相对文件 |
| VVD fixup（12 字节） | lod/sourceVertexID/numVertexes | 顶点与切线共用映射；LOD0 无 fixup 的受控样本先行 |
| VVD fat vertex（48 字节） | 0 weight[3] float，12 bone[3] byte，15 numbones byte，16 position[3] float，28 normal[3] float，40 uv[2] float | `mstudioboneweight_t/mstudiovertex_t`；切线独立 float[4] |
| VTX header（36 字节） | 0 version=7，4 vertCacheSize，8 maxBonesPerStrip u16，10 maxBonesPerTri u16，12 maxBonesPerVert，16 checksum，20 numLODs，24 materialReplacementListOffset，28 numBodyParts，32 bodyPartOffset | `optimize.h::FileHeader_t`；pack(1) |
| VTX vertex（9 字节） | 0 boneWeightIndex[3]，3 numBones byte，4 origMeshVertID u16，6 boneID[3] | 软件组为全局骨索引；硬件组为硬件槽位，不可混用 |
| VTX strip（27/35 字节） | 4 个 int，numBones i16，flags byte，numBoneStateChanges int，boneStateChangeOffset int；v49 另加 numTopologyIndices/topologyOffset | `StripHeader_t/StripHeader_v49_t`；布局由实际格式路径判定 |
| VTX strip group（25/33 字节） | numVerts/vertOffset/numIndices/indexOffset/numStrips/stripOffset 各 int，flags byte；v49 扩展需继续核对 | `StripGroupHeader_t/StripGroupHeader_v49_t` |

VTX7 不足以决定 strip/header stride：本仓库还提供 v49 扩展和 STRIPGROUP_IS_MDL49=0x80。必须追踪 writer 实际写法和运行时分支，再冻结输出路径。flags 有 TRILIST=1/TRISTRIP=2，HWSKINNED=2（不同 enum）；不能仅靠三角形索引正确就宣称硬件调度合法。

checksum 是格式关联字段，不是任意最终文件哈希；writer 算法包含历史 32 位算术，Android LP64 不可复制 long* 读取。`source_checksum_snapshot()` 已实现固定 uint32 小端快照算法，尚无参考编译器 golden：

- `write.cpp:2978` 将 header checksum 清零，逐 4 字节累计 `sum = (sum << 1) + ((sum & 0x08000000) ? 1 : 0) + word`，模 2^32；反馈位是 bit 27。
- 原版每轮把累加器存回 header，因此读取偏移 8 的 word 时，实际读到当前累加器。API 忽略输入槽值并复现这一时序，不能始终用零替代该 word。
- 原版缓冲区由 `kalloc` 清零，末尾不足 4 字节按零填充读取；API 不越界读取。
- 此快照位于 WriteStringTable 之后、AssignMeshIDs / 设置最终 length 之前；其后还有 VVD/VTX 输出及 FixupToSortedLODVertexes、Clamp_RootLOD。最终文件不能当该快照直接重算比较。
- 手算反馈/溢出/尾字节向量与独立 byte-mutating 模拟通过；这些是结构算法测试，不是原工具或引擎验收。

`v1support.cpp:186` 明确将 SMD 的纹理 V 转为 `1-V`。当前几何准备仍保持输入 UV；此翻转将在明确的 writer 转换阶段实施，避免前端/导出重复翻转。坐标默认旋转与切线生成尚未冻结。

## VVD4 独立序列化状态

`write_vvd4()` 参照 `write.cpp::WriteVertices` 与 `studio.h::vertexFileHeader_t/GetVertexData/GetTangentData`：header=64，vertexDataStart=64（16 字节对齐），tangentDataStart=64+48N（4 字节对齐），总长=64+64N；单 LOD，无 fixup，两个 fixup 字段为零。最终化 unused LOD counts 重复最后有效 LOD 的数量，参见 `write.cpp:3711`。顶点/切线顺序由调用者明确提供，序列化不改变顺序，不进行坐标、UV、法线或切线生成。只支持正权重、最多3骨、骨号0..127与正交单位切线框架；这是受控 API 限制，不是原版全部合法输入范围。

独立 Python 标准库按固定格式解码自建两顶点输出，覆盖 header、单/双骨、padding、属性和 +/-1 handedness。尚未连接 MDL/VTX、原编译器或目标引擎；仅可称“VVD 布局结构验证”。

## 受控切线算法

`generate_tangents()` 接收 final-space 顶点和三角形：计算 UV 导数，各三角形 S/T 分别归一化后累加到共享顶点，再将 S 正交于单位法线并归一化；`dot(cross(S,T),N)` 决定 w=+/-1。参考位置为 `mathlib_base.cpp:3895` 与 `simplify.cpp:5743`。保持输入顺序、不会自动拆分顶点。使用 double 和显式 1e-12 退化阈值，与原版 float/SMALL_FLOAT/ZBrush 路径不同；镜像混合、退化、未引用点、相消明确拒绝。V 翻转前后分别测试 w=+1/-1，输出通过 VVD 验证；尚无原编译器采样对照。

`generate_tangent_mesh()` 在严格生成器前按每三角形/顶点的 handedness 拆分共享镜像 seam；保留原编号，副本确定性追加并返回来源映射，不改变绕序。此拆分是独立重写的受控策略，不是原版算法一致性声明。需在完整材质网格上计算，再复制最终切线到 16 位块，不能分块后独立累加切线。`prepare_tangent_chunks()` 先调用 `quantize_tangent_inputs()` 将位置/法线/UV 舍入至实际 binary32 值（拒绝 NaN/溢出），再实现上述 final-space 顺序，返回 16 位索引块与双重来源映射，不重新生成切线。单块上限 65536、累计保留副本上限 100 万，不代表峰值内存限制。真实索引 65535 和三角形整体迁移测试通过。当前尚未连接 source-space 分块管线。

分块链路的量化早于导数/handedness；2^24 邻近值舍入重合导致的几何/UV 退化会拒绝，避免按不可写出的 double 差值生成切线。此阶段不做归一化、去重、UV 翻转或权重转换，底层切线 API 不隐式量化。正交化投影除以 `dot(N,N)`，处理单位法线容差。切线累加仍为 double，最终切线写出舍入，尚无原版 float 路径等价结论。

VVD writer 的切线框架检查使用实际 binary32 舍入后的 normal/tangent xyz；权重和同时检查输入与舍入值，拒绝舍入后越过既有容差的临界输入。权重保持输入顺序/值的直接舍入，不做重归一化；`1/3` 位模式回归固定为 `0x3eaaaaab`。这些容差是本项目受控契约，不是 Source 全部合法输入范围的证明。

## SMD 绑定空间材质准备

`prepare_smd_materials()` 的 UV 策略必须显式给定：Preserve 或 FlipV；FlipV 参照 `v1support.cpp:186`，不可在上游预翻转后再次应用。归一化法线、量化位置/法线/UV 后按规范权重与属性精确去重，同材质共享切线累加，之后拆分/分块。保持材质首次出现与材质内三角形顺序，来源映射指向原角点首次出现。此 API 不转换位置的坐标基（但舍入为 binary32）、骨架或动画，不执行默认旋转/静态骨折叠。`studiomdl.cpp:9642` 的默认 Z 旋转和 `simplify.cpp::MakeStaticProp` 不可脱离骨架/动画单独套到网格上；本阶段不声明 Source 坐标一致性。

## 单 body 顶点池偏移契约

`assemble_vertex_pool()` 拼接材质内各块，`firstVertex` 为顶点元素偏移，局部索引寻址 `pool[firstVertex+index]`；不能当字节偏移。Source `write.cpp:2422` mesh.vertexoffset 为顶点数，`:2427/:2432` model.vertexindex/tangentsindex 为各自外部数据流字节偏移（48/16 字节跨度）。此 API 只生成前者的单 body 中间映射，不分配最终 MDL mesh 或 VTX stripgroup，也不生成多 body model 偏移。调用 `validate_vvd4()` 复用实际数值校验，已移除原来丢弃结果的临时 VVD 缓冲。验证器成功路径无输出缓冲分配，返回 vertexDataStart/tangentDataStart/byteLength（字节），writer 在写出前复用它；这不是独立文件验证器。计数预算仍不是总峰值内存预算。

## 多 body 外部流契约

`prepare_model_stream()` 在一致的规范骨架/绑定姿态下按 body 顺序拼接；body.vertexByteOffset=firstVertex*48，tangentByteOffset=firstVertex*16。这些偏移相对各自数据块，不含 VVD header；文件位置还需加 layout.vertexDataStart/tangentDataStart。48 字节顶点使各 body 起点自然 16 字节对齐，切线自然 4 字节对齐，无需额外 padding。block.firstVertex 保持 body-relative；全局寻址为 body.firstVertex+block.firstVertex+localIndex。当前不输出最终 MDL bodypart，也不处理动画/默认旋转。

## 默认材质/skin 中间契约

参考 `write.cpp:1631–1661` 的纹理表/skin 引用与 `:2419` mesh.material，当前流输出全局精确材质名表，按 body/block 首次遇到分配 ID；body.materialIds 与 blocks 平行，重复材质/chunk 复用 ID。defaultSkin 为 0..N-1 的单组恒等映射，限制 N<=32768 以保持非负 signed-short 引用。没有序列化 MDL 表，也没有纹理组/替换、材质解析、名称归一化或 Source 等价性承诺。

## 绑定空间几何范围

`bindBounds` 为各 body 及整体流实际 binary32 位置的 AABB，初值取首个顶点，不自动包含原点，允许平面/轴零厚度。它不是 sequence.bbmin/bbmax（`write.cpp:661`）、header hull/view bounds（`:2872–2874`）、碰撞或 hitbox 范围；尚未定义动画范围生成策略，不能直接替代最终 MDL 字段。

## 顶点流中间结构验证

`validate_model_stream()` 先校验 VVD 数值，再要求 body/block 依次完整覆盖共享池、偏移单位匹配、局部索引有效且引用所有块顶点、来源数组等长、材质 ID/名称匹配且按首次出现分配、skin 恒等且所有材质被用到、bounds 与实际 binary32 几何精确一致。累计索引仍限 100 万。检查范围不包括原始角点来源值认证、骨架/动画语义或 MDL/VTX 文件布局；不能替代独立多文件验证器。

## mesh 中间规划

`plan_meshes()` 先运行结构校验，再在各 body 内将连续同材质块合并到最多 65536 顶点的 mesh。参照 `public/optimize.h:47` 的 unsigned-short origMeshVertID：mesh 内寻址为 block.meshVertexOffset+localIndex，最大 65535；共享池寻址为 body.firstVertex+mesh.firstVertex+上述值。mesh.firstVertex 是 body-relative 顶点单位。超限从下一完整块开启新 mesh，不拆块或复制数据。此为受控布局策略，不是硬件骨骼 palette/stripgroup 分配，不声明原优化器等价；退化合成边界数据仅用于结构测试。

## palette 批次中间契约

参照 `public/optimize.h::Vertex_t`，`PaletteVertex` 分别保留 meshVertex、numBones、原 VVD weightIndices 与 paletteSlots；palette.bones 为槽到全局骨骼映射。`plan_palettes()` 从有效 mesh 规划按三角形顺序贪心分批，调用者显式选择 1–128 槽，单三角形超限拒绝。批内按 meshVertex 复用，跨批可复制，累计副本<=100 万；mesh<=65536 保证本地 uint16 索引范围。每批完整列出槽位，不复用历史硬件状态，不实现最终 stripgroup/bone-state-change 表。测试只证明映射/顺序与边界契约，不证明目标硬件可用或 Source 优化等价。

## palette 结果验证

`validate_palette_plan()` 与生成器分离，反查有效源流的 mesh 三角形序列，要求批次覆盖顺序完全一致、每个 mesh 顶点唯一、权重槽不丢失/重排且映射到相同全局骨骼，未用权重槽清零、所有批次顶点和 palette 骨骼被引用。校验批次数量/预算和 body/mesh 对应关系；允许合法更细分批，不检查贪心最优或首次槽顺序。期望索引暂存受原始累计 100 万索引上限限制。未涉及 VTX 字节偏移、stripgroup/state-change 表或引擎验收。

## DX90 strip/group 中间契约

`plan_strips()` 验证 palette 后按批次生成三角形列表 strips。一个 group 的累计顶点数<=65536；跨 strip 不去重，超限整批移至下一组。索引为 group-relative uint16；strip.firstIndex/firstVertex 是相应数组的元素偏移，不能当磁盘字节偏移。每 strip 完整列出 hardware slot 到全局骨骼的赋值，未实现历史状态复用。依据 `optimize.cpp` 的 shader 分支，maxVertexBones 是单顶点最大权重数，区别于固定功能路径的 unique-bone count。当前只提供非 Flex DX90 规划，不序列化 VTX flags、topology、相对字节偏移，不证明引擎/硬件或优化等价。边界测试含实际组索引 65535 及下一组归零。

## VTX49 group 局部写出

`write_vtx49_groups()` 返回按 body/mesh/group 标识的独立可重定位块，不是完整 VTX 文件。布局为 group header 33、vertex 9、index 2、strip header 35、bone assignment 8 字节，所有字段显式小端。group flags=0x82（MDL49|HW），strip flags=1（trilist），topology count/offset=0。顶点未用 boneID=255；strip index/vertex offset 为元素，boneStateChangeOffset 相对本 strip 头按字节计。每 strip 完整赋值 palette，无历史状态复用。累计字节预算检查，Python struct 独立解码验证双 strip 非零起点和相对 owner。空 topology 的目标引擎接受性尚未确认；不得视作完整格式/编译能力。

## VTX v7 容器结构与联合 fixture 检查

`write_vtx7()` 显式写出 36-byte file、8-byte replacement list、8-byte body/model、12-byte LOD、9-byte mesh 层级，单 LOD、每 body 一个 model、无 replacement。每 mesh 的 33-byte group headers 连续，三项 group-relative 数据字节偏移重定位；strip/palette payload 内部关系不变。checksum 由调用者提供，未与 MDL 自动关联。cache-size hint=32/maxBonesPerVert=3/maxBonesPerTri=min(9,paletteLimit)，仍需目标硬件验证。完整文件输出预算受限，但多个中间缓冲同时驻留不是聚合峰值预算。独立 decoder 覆盖多 body/mesh/group；另有 fixture 专用双 body/双骨 VVD-VTX 权重映射反查及 checksum/偏移/权重/截断负例。后者基址为 fixture 已知值，不具备 MDL reader，不能视作三文件兼容证明。

## MDL body/model/mesh 局部块

本分支 `serializedstudioptr_t` 占 8 字节，`mstudiomodel_t` 为 156（vertexdata offset108、16字节、unused24），不是 Viewer legacy stride148；mesh 为116（vertexdata offset48、LOD counts offset52），bodypart 为16。`write_mdl49_body_block()` 显式写局部表与名称，单 model/body；model>=65536 顶点拒绝，名称>63字节拒绝。mesh.modelindex 是负 owner-relative 偏移，mesh.vertexoffset 为 model-relative 元素，model.vertexindex/tangentsindex 为 VVD 数据块相对字节。mesh IDs 全局连续，8个LOD槽重复最终计数，运行时指针清零。radius/center 暂零且 model 标签暂取 body 名，不是最终完整 MDL，不用于发布/引擎验收。完整 header/bones/material/sequence 和 profile 区分仍待实现。

## MDL 材质/Skin 局部块

`write_mdl49_material_block()` 使用64-byte texture records；名称偏移相对于所属texture记录，其他字段清零。单 Skin identity family 使用little-endian int16，每个值为材质ID（0..32767），4字节尾对齐。返回textureOffset/count、skinOffset/referenceCount，offset当前相对局部块，未来完整header必须加块基址；目录表尚未写出。名称保持精确字符串，局部限制非空、≤4096字节且拒绝NUL。独立decoder验证双材质以及整块嵌入时名称偏移无需重写。不是完整MDL/材质搜索语义或引擎接受证明。

## MDL cdtexture 目录块

`write_mdl49_directory_block(directories, blockFileOffset)` 写4字节offset表和NUL结尾字符串，末尾4对齐。blockFileOffset为显式MDL文件位置；每项存完整文件起点相对signed32偏移，不是表项或局部块相对偏移。返回tableFileOffset/count，移动块必须重建。支持空列表及空目录，精确保留顺序/字节；局部profile限制128项、每项4096字节，拒绝NUL、不对齐基址、输出预算或signed32文件范围越界。独立decoder检查file offset512嵌入。尚无完整header/材质搜索路径语义或引擎验收。

## Bind pose 准备契约

`prepare_bind_pose()` 仅处理显式输入空间。局部弧度Euler按Rz*Ry*Rx生成xyzw quaternion；row-major affine3x4作用于column vectors，父矩阵乘局部矩阵生成boneToPose，刚性转置逆生成poseToBone。dense parent-first/≤128骨/唯一名称/time0完整姿态为前提；输入与累计矩阵须有限且不超binary32范围。double运算不承诺Source float逐位一致，尚未量化矩阵或验收量化后逆误差。没有默认旋转/缩放/realignment/骨骼折叠或动画转换，也没有二进制骨骼记录。组合轴显式基向量与矩阵逆测试只证明当前数学契约。

## Bind-only 骨骼记录

`write_mdl49_bind_bones()` 使用216-byte记录：parent4/controllers8/pos32/quat44/rot60/scales72/poseToBone96/alignment144/flags160/proctype164/procindex168/physics172/surface176/contents180/unused184。字符串owner-relative。flags/contents/surface显式提供，不推导；controllers/physics=-1、scales零、alignment identity、无procedure。独立decoder检查binary32样本矩阵/quat及反变换，但不是通用量化误差验收。未含动画压缩、默认旋转/realignment或完整MDL。

## 骨骼半球与名称查找表

Bind-only writer对单位qAlignment采用w<0时整体翻转quaternion的半球规则，旋转矩阵保持不变（不宣称Source浮点逐位等价）。`write_mdl49_bone_name_table()`以ASCII case-insensitive字典序输出原骨骼byte ID，尾4对齐，骨架不重排；拒绝非ASCII及case-fold重名。它是显式受限profile，不承诺locale/Unicode比较语义，未接header。负w、大小写排序/冲突、非ASCII及预算回归通过。

## LOD0骨骼使用标记

`derive_lod0_bone_usage(source,stream)`先验证canonical bind skeleton及完整model stream，实际正权重对应骨标记BONE_USED_BY_VERTEX_LOD0=0x400，再向所有祖先传播；未使用且无已使用后代的骨返回0。返回独立flags，不修改contents/surface或其他使用位。stream不包含骨名/来源，exact canonical ID一致是调用者前提，不能认证来源；不支持attachment/hitbox/animation标记或骨折叠。测试含child-only、unused骨、写出flags及非法权重/索引/流偏移。

## 同源bind准备入口

`prepare_bind_model()`由同一ModelDocument构建stream及骨骼局部字节，返回stream/lod0Usage/boneBytes/boneNameTable；属性flags必须为0，由实际权重推导，contents/surface显式提供。跨body复用canonical骨架检查及bind容差1e-6。byteBudget合计限制两骨骼字节块，不限制stream或聚合峰值内存。返回数据可变，修改后必须重新验证；不证明来源、不转换坐标、不输出完整MDL。双body关联、骨名/bind差异、flags及预算负例覆盖。

## 可变bind结果复验

`validate_prepared_bind_model(source,prepared,properties,budget)`先检查两个字节块合计预算，验证stream并重新推导usage，比较显式source及零flags属性重建的骨骼字节/名称表。测试拒绝usage/flags/表篡改、截断、非法stream、bind及surface变化。复用writer而非独立解码；不认证stream的几何/来源，不保证它等于原document生成结果，也不认证最终坐标空间或引擎兼容性。

## 用户提供的模型组参考

独立Python检查显式profile：Mika为MDL49/model148/VTX group33-strip35；Phoenix为MDL48/model148/group25-strip27。两者mesh flags均0，版本或flags不能单独当通用布局探测规则；本地参考源码model156仍单独保留。按MDL实际body/model/mesh定位VVD顶点，检查checksum、长度、外部48/16字节偏移、索引和权重槽范围及strip跨度，含损坏负例。Review后按strip顺序更新硬件palette并检查实际索引引用的硬件槽→VVD权重骨骼，含合法范围内错误bone映射负例；补VTX层级数组跨度检查。不验证ANI/PHY/material或引擎，不是重写编译输出golden。

## HL2 VVD参考

五组fixture为6或7 LOD。独立检查fixup范围、LOD0区间无重叠完整覆盖、按level>=rootLOD累加与各LOD count一致，并检查顶点有限值、权重（边界1e-6、总和1e-4容差）和checksum。无fixup文件只验证count单调及存储跨度，不认证各LOD VTX。Fast DX90 VTX为空，仅记录缺失，不算三文件通过。MDL44/ANI/PHY与各级VTX解码尚未覆盖；不改变writer严格契约、不计LOD编译完成。

## HL2 ANI块区间参考

四组MDL48 fixture的348/352/356字段提供ANI名称/块数/表，block0=(0,0)，外部块数16/3/5/3。独立测试验证显式名称元数据及连续块区间至ANI尾，含截断/表偏移/名称/计数/区间损坏；不依据MDL路径访问文件。观测前缀416字节不解析、不推广为通用header，不检查动画描述/section或压缩内容，也不能认证替换的同长度ANI内容。此为span证据，不是ANI编译或动画验收。

## HL2动画描述关联

四组108条animdesc按100-byte fixture布局验证baseptr/name/fps/frame及直接block/index；Classic三条sectioned按runtime规则检查实际选中section，frames>sectionframes时末帧选择frames/sectionframes+1。共122外部引用，检查block-relative index至少容纳4-byte动画链头；本地block0的index始终相对animdesc，包含index0（不可当空引用跳过）；block=-1为recompile-required，此fixture profile拒绝。未用section不强行解释。直接及独立末帧越界块号/索引/表负例通过；不解码链/通道、IK或zeroframe，不计动画语义验收。

## HL2动画链结构

122个引用的骨链按4-byte记录头遍历：检查骨ID范围/唯一、255空sentinel、flags、正向nextoffset、raw payload和通道首RLE段valid/total及跨度。骨链范围限于对应块（本地限MDL）。Review补拒绝通道指回固定payload、nextoffset进入固定payload与链尾伪sentinel。仅检查首RLE段，尚未完整验证变长RLE与后续记录重叠、所有帧或采样结果；合成损坏负例通过。尚不计压缩动画完整验证。

## 实验性bind容器拼装

`write_mdl49_bind_container`显式profile为header408/model156/mesh116/bone216，将已复验骨块、名称表、body、材质/Skin和directory接入header。骨/纹理字符串保留owner-relative；directory按最终位置构建file-relative。显式checksum，不实现snapshot/finalization。length与偏移限signed32、总输出budget；中间内存峰值未计。零sequence/animation、hull/view等元数据及hdr2，禁止当可加载模型产物。独立fixture reader及损坏偏移/C++预算元数据负例覆盖；尚无引擎验收。

容器review：双body/双material独立fixture覆盖第二body外部VVD144/48偏移、meshID/material、model156跨度/runtime零、mesh116尾零与Skin，以及嵌套偏移损坏。C++补空directory及预算<408提前拒绝。尚未提供通用容器reader。

## 实验性bind三文件组

`write_experimental_bind_group`复验bind输入并生成model156 MDL/VVD4/VTX7，显式checksum共享；总预算依次扣除三个结果大小，成功后整体返回、不发布文件，仍无峰值内存预算。MDL驱动fixture decoder用实际body/model/mesh及48/16字节偏移定位VVD，与VTX hardware palette权重核对；包含双body/material、checksum/偏移损坏与exact总预算。零动画，无最终空间转换或checksum finalization，不计编译输出/引擎验收。源骨ID关联仍为调用前提，不认证几何provenance。

三文件组review补canonical VVD64/48/16布局、单LOD的8个count一致、骨表与model/mesh、VTX声明数组完整跨度及blend范围；损坏区块/骨数/group/state表偏移拒绝。paletteLimit提前检查，预算扣减由writer上限契约保证。读取仍是fixture profile，不证明通用格式或引擎语义。

## 合成bind动画/序列（最新状态）

容器新增 `__bind` animdesc100及seqdesc212。animdesc baseptr→file0、30fps/1frame、block0/index100→255空链，名称owner-relative；seqdesc baseptr→file0、1×1 blend int16 anim0、无pose参数、ACT_INVALID、每骨weight1。新增字节参与总budget，目录绝对地址重建；独立decoder验证字段/引用和损坏负例。此前零动画/sequence描述为历史状态；源QC/SMD动画未编译，sequence bounds/hull/view保持0，仍不声明引擎可用。

## 动画回读与SMD导出（当前状态）

`decode_animation`仅支持本工具六通道dense骨链，验证所有RLE帧覆盖、canonical物理布局/next/尾部及binary32尺度；拒绝运行时1/1整片常量特例作为中间段。Viewer独立CPU读取扩到300帧根三轴位置/子三轴旋转。sequence bounds为源帧和解码帧的并集，binary32向外取整；双采样累计≤1000万vertex-frames，仍无插值/引擎float矩阵误差包络。`write_smd`输出规范骨架/姿态/材质/显式权重，限8MiB默认预算，名称不可表示或case-fold冲突拒绝；300帧文本往返通过。无完整MDL反编译命令。普通49项和相关7项ASan/UBSan通过。

## Profile 与主机实验入口

`MdlModelProfile` 显式区分 Local156/Legacy148；MDL49 不能决定 model stride。主机 `experimental-build` 使用 Legacy148、+Z90/FlipV和本地checksum最终化，输出新目录中的model三文件，不复制材质，不提供原子发布/进程死亡恢复；正式compile/decompile与Android任务仍禁用。直接复用Viewer CPU reader读取生成的几何/骨骼/三帧源动画，修复seqdesc weightlistindex=156（148为numautolayers），不等同GL/设备/引擎验收。

本地checksum快照清零length/checksum/全局mesh IDs后运行32位Source算法，写MDL8/VVD8/VTX16；重复调用稳定，异常不修改组。不声明原版优化/字符串顺序或snapshot逐位等价。跨clip bounds总工作量≤1000万vertex-frames，binary32向外舍入，仍无插值/量化包络。普通48项/相关7项ASan+UBSan通过。

## 源动画实验组（覆盖此前未编译源动画的状态）

协调+Z90转换根骨bind/clip与网格/normal，子local不变，FlipV单次。六通道ANIMROT/ANIMPOS RLE按runtime先rotation表后position表；dense0起帧、有限binary32共享scale、int16量化，scale不足/通道或骨span>signed16拒绝。跨clip尺度写骨72/84，动画块100/212表、1×1 blend、fps/loop/lastframe/淡变和重定位。动画组三文件同显式checksum、总budget；旧synthetic bind为不可达padding。sequence AABB为源帧蒙皮采样结果，不是插值/量化包络；view/hull仍0。独立300帧解码两段RLE，核对Z90 root运动。普通46项通过，新路径5项sanitizer通过。仍缺最终checksum、model profile资格、压缩/IK/movement/完整QC与引擎验收，CLI保持禁用。

## P0 未关闭项

- 完整 MDL49 header、bone/model/mesh/texture/skin/sequence/animation 的字段、stride、相对引用和默认值表。
- 实际 DX90 writer 与 datacache/studiorender 消费端的 strip stride、状态变更、硬件骨骼上限及 flags 对照。
- checksum、坐标默认旋转、UV 翻转、法线/切线和动画压缩的参考结果。
- 每 mesh 索引容量、拆分策略、总峰值预算及三角绕序。
- 参考编译器/目标引擎的可运行验证，不由 host 自测代替。

## 样本与验收路线

三个样本为本项目自建文本，无第三方游戏资源：

| 样本 | 输入预期 | 用途 |
|---|---|---|
| triangle | 1 骨、1 三角形、3 属性顶点、1 帧 | 最小文件组与索引关联 |
| shared-quad | 1 骨、2 三角形、4 属性顶点、1 帧 | 顶点共享，禁止强制展开成 6 个独立属性顶点 |
| two-bone | 2 骨、1 三角形，第三顶点双骨各 0.5、1 帧 | 层级、权重、全局骨到硬件槽位映射 |

expected.json 仅是源工程的人工预期，不是原编译器 golden 输出。当前测试检查其一致性；已实现受控 SMD parser，完整 Source SMD 语义仍未覆盖。后续需增加 UV/法线接缝、循环动画、非法输入、版本/缺依赖、取消和预算样本。

参考编译器路线：在具备 Source 工具依赖的桌面环境构建本分支，或选定明确版本的兼容工具；记录源码提交、工具哈希、命令行、gameinfo/搜索根、stdout/stderr、退出码和输出组哈希。不同分支工具不能直接作为本分支全部语义的权威结果。此仓库尚无已验证可运行编译器，状态 blocked。

目标引擎路线：固定游戏/引擎构建与 profile，将模型组置于隔离测试资源目录；记录加载日志、渲染、骨骼蒙皮和后续动画结果。当前无已建立的目标引擎验收结果，状态 blocked。

第31–40轮补充：当前无 bbox/PHY 的实验动画组按参考 `write.cpp` 默认取第一条 sequence 范围到 hull104/116，view128/140保持零；范围仍只含源/解码离散帧，未证明插值/runtime float蒙皮包络。受限 `read_experimental_group_geometry/animations` 从已生成 Legacy148 三文件恢复最终空间骨架/三角形/材质/权重及基础动画，不做逆旋转/逆UV。限制≤64MiB输入、≤240000角点、≤1000000姿态；拒绝非单LOD、fixups、非规范strip/RLE、Flex/IK/Attachment/Hitbox/controllers/include/hdr2。300帧恢复与独立Viewer比较、再生成误差和损坏结构回归通过；不承诺任意MDL读取、元数据保留、QC工程重建或引擎资格。

第41–50轮：生成profile拆出工程提供 `experimental-decompile mdl vvd vtx new-directory`；只支持工具自生成Legacy148组，逆默认坐标/UV后输出QC、body/animation SMD，保留材质目录（包括空目录）、名称、fps/loop。输出使用固定编号，不以输入名称创建路径；总文本32MiB/单SMD8MiB，输入64MiB，新目录排他创建并在写出后frontend检查。不具备原子发布/进程死亡恢复。当前QC无法表达的自定义surface、contents、header flags拒绝。普通全套50测试与相关3项ASan/UBSan通过，不能推导任意PC模型/原编译器/引擎资格。

规范化比较要独立于 writer：三角索引还原后的属性、材质、骨层级/绑定、权重与采样变换；容差待参考数据建立后冻结。不能以 reader/writer 共享布局通过自测替代独立验证。
