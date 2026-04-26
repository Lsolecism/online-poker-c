#!/bin/bash

# 重命名扑克牌图片，使其与后端映射一致
# 后端映射：1-4=3, 5-8=4, 9-12=5, 13-16=6, 17-20=7, 21-24=8, 25-28=9, 29-32=10, 33-36=J, 37-40=Q, 41-44=K, 45-48=A, 49-52=2, 53=小王, 54=大王
# 
# 当前图片内容映射（根据用户说明）：
# 1-4: A
# 5-8: 2
# 9-12: 3
# 13-16: 4
# 17-20: 5
# 21-24: 6
# 25-28: 7
# 29-32: 8
# 33-36: 9
# 37-40: 10
# 41-44: J
# 45-48: Q
# 49-52: K
#
# 需要映射到后端：
# 1-4: 3 (当前9-12的内容)
# 5-8: 4 (当前13-16的内容)
# 9-12: 5 (当前17-20的内容)
# 13-16: 6 (当前21-24的内容)
# 17-20: 7 (当前25-28的内容)
# 21-24: 8 (当前29-32的内容)
# 25-28: 9 (当前33-36的内容)
# 29-32: 10 (当前37-40的内容)
# 33-36: J (当前41-44的内容)
# 37-40: Q (当前45-48的内容)
# 41-44: K (当前49-52的内容)
# 45-48: A (当前1-4的内容)
# 49-52: 2 (当前5-8的内容)

CARD_DIR="/home/yiyu/CLionProjects/puker_frontend/src/assets/puker"
TEMP_DIR="/tmp/puker_cards_rename_$$"

# 创建临时目录
mkdir -p "$TEMP_DIR"

echo "复制文件到临时目录..."
cp "$CARD_DIR"/*.png "$TEMP_DIR/" 2>/dev/null || {
    echo "错误：无法复制文件"
    exit 1
}

cd "$TEMP_DIR"

echo "开始重命名文件..."

# 使用两步重命名避免冲突
# 第一步：将所有文件重命名为临时名称（加1000前缀）
for i in {1..54}; do
    if [ -f "${i}.png" ]; then
        mv "${i}.png" "temp_${i}.png"
    fi
done

# 第二步：根据映射关系重命名
# 当前9-12（3）-> 后端1-4（3）
for i in {9..12}; do
    old_i=$((i - 8))  # 9->1, 10->2, 11->3, 12->4
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (3)"
    fi
done

# 当前13-16（4）-> 后端5-8（4）
for i in {13..16}; do
    old_i=$((i - 8))  # 13->5, 14->6, 15->7, 16->8
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (4)"
    fi
done

# 当前17-20（5）-> 后端9-12（5）
for i in {17..20}; do
    old_i=$((i - 8))  # 17->9, 18->10, 19->11, 20->12
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (5)"
    fi
done

# 当前21-24（6）-> 后端13-16（6）
for i in {21..24}; do
    old_i=$((i - 8))  # 21->13, 22->14, 23->15, 24->16
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (6)"
    fi
done

# 当前25-28（7）-> 后端17-20（7）
for i in {25..28}; do
    old_i=$((i - 8))  # 25->17, 26->18, 27->19, 28->20
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (7)"
    fi
done

# 当前29-32（8）-> 后端21-24（8）
for i in {29..32}; do
    old_i=$((i - 8))  # 29->21, 30->22, 31->23, 32->24
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (8)"
    fi
done

# 当前33-36（9）-> 后端25-28（9）
for i in {33..36}; do
    old_i=$((i - 8))  # 33->25, 34->26, 35->27, 36->28
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (9)"
    fi
done

# 当前37-40（10）-> 后端29-32（10）
for i in {37..40}; do
    old_i=$((i - 8))  # 37->29, 38->30, 39->31, 40->32
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (10)"
    fi
done

# 当前41-44（J）-> 后端33-36（J）
for i in {41..44}; do
    old_i=$((i - 8))  # 41->33, 42->34, 43->35, 44->36
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (J)"
    fi
done

# 当前45-48（Q）-> 后端37-40（Q）
for i in {45..48}; do
    old_i=$((i - 8))  # 45->37, 46->38, 47->39, 48->40
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (Q)"
    fi
done

# 当前49-52（K）-> 后端41-44（K）
for i in {49..52}; do
    old_i=$((i - 8))  # 49->41, 50->42, 51->43, 52->44
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (K)"
    fi
done

# 当前1-4（A）-> 后端45-48（A）
for i in {1..4}; do
    old_i=$((i + 44))  # 1->45, 2->46, 3->47, 4->48
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (A)"
    fi
done

# 当前5-8（2）-> 后端49-52（2）
for i in {5..8}; do
    old_i=$((i + 44))  # 5->49, 6->50, 7->51, 8->52
    if [ -f "temp_${i}.png" ]; then
        mv "temp_${i}.png" "${old_i}.png"
        echo "重命名: ${i}.png -> ${old_i}.png (2)"
    fi
done

# 53和54保持不变（小王和大王）
if [ -f "temp_53.png" ]; then
    mv "temp_53.png" "53.png"
    echo "保持不变: 53.png (小王)"
fi
if [ -f "temp_54.png" ]; then
    mv "temp_54.png" "54.png"
    echo "保持不变: 54.png (大王)"
fi

# 将重命名后的文件复制回原目录
echo ""
echo "复制文件回原目录..."
cp *.png "$CARD_DIR/" || {
    echo "错误：无法复制文件回原目录"
    rm -rf "$TEMP_DIR"
    exit 1
}

# 清理临时目录
echo "清理临时文件..."
rm -rf "$TEMP_DIR"

echo ""
echo "✓ 重命名完成！"
echo ""
echo "验证："
echo "  后端1-4应该显示3，对应文件: 1.png, 2.png, 3.png, 4.png"
echo "  后端29-32应该显示10，对应文件: 29.png, 30.png, 31.png, 32.png"
echo "  后端45-48应该显示A，对应文件: 45.png, 46.png, 47.png, 48.png"
echo "  后端49-52应该显示2，对应文件: 49.png, 50.png, 51.png, 52.png"
