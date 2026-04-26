<script setup>
import { ref, onMounted, onBeforeUnmount, computed, watch } from 'vue'
import { getRoomInfo, sendFriendRequest, getWebSocketUrl } from '../utils/api.js'
import { useUserStore } from '../stores/userStore'
import { useGameStore } from '../stores/gameStore'
// 导入头像图片
import landlordAvatar from '../assets/avatar/landlord.jpeg'
import peasantAvatar from '../assets/avatar/peasant.jpeg'
import npcAvatar from '../assets/avatar/npc.png'

const props = defineProps({
  roomId: {
    type: Number,
    required: true
  }
})

const emit = defineEmits(['leave-game', 'back-to-room', 'token-expired'])

// 使用 Pinia stores
const userStore = useUserStore()
const gameStore = useGameStore()

// 调试：检查 store 方法
console.log('gameStore methods:', Object.keys(gameStore))
console.log('sortHandCards exists:', typeof gameStore.sortHandCards)

// WebSocket 连接（保留在组件中，因为需要管理连接生命周期）
const ws = ref(null)
// 前端本地标志：是否已接收到本人的手牌（用于控制"等待接收手牌"提示）
const handReceived = ref(false)
// 聊天输入框的ref
const chatInputRef = ref(null)

// 右键菜单相关
const showContextMenu = ref(false)
const contextMenuTarget = ref(null) // 目标玩家的uid
const contextMenuPosition = ref({ x: 0, y: 0 })

// 错误处理：打印错误并返回主页面
const handleError = (errorMessage, error = null) => {
  console.error('游戏错误:', errorMessage, error)
  alert(`错误: ${errorMessage}`)
  
  // 清理资源
  if (gameStore.ws) {
    gameStore.ws.close()
    gameStore.setWebSocket(null)
  }
  gameStore.reset()
  
  // 返回主页面
  emit('leave-game')
}

// 加载房间信息
const loadRoomInfo = async () => {
  console.log('========== loadRoomInfo() 开始 ==========')
  console.log('参数:', {
    roomId: props.roomId,
    roomIdType: typeof props.roomId
  })
  
  try {
    console.log('→ 调用 getRoomInfo API...')
    const data = await getRoomInfo(props.roomId)
    console.log('✓ API 调用成功，返回数据:', {
      room_id: data?.room_id,
      is_started: data?.is_started,
      player_count: data?.player_count,
      player_ids: data?.player_ids,
      owner_id: data?.owner_id
    })
    
    gameStore.setRoom(data)
    console.log('✓ 房间信息已保存到 gameStore')
    console.log('gameStore.room:', {
      room_id: gameStore.room?.room_id,
      is_started: gameStore.room?.is_started,
      player_count: gameStore.room?.player_count
    })
    
    console.log('========== loadRoomInfo() 完成 ==========')
    return true // 返回成功标志
  } catch (err) {
    const errorMsg = err.message || '获取房间信息失败'
    console.error('========== loadRoomInfo() 失败 ==========')
    console.error('错误详情:', {
      error: err,
      status: err.status,
      message: errorMsg,
      data: err.data,
      roomId: props.roomId
    })
    
    if (err.status === 401) {
      console.error('✗ Token 过期，通知父组件处理')
      // token 过期，通知父组件处理（会跳转到登录页）
      emit('token-expired')
      return false
    } else {
      // 其他错误：可能是网络问题或房间不存在
      // 刷新时如果是网络问题，不应该立即跳转，而是提示用户
      console.warn('⚠ 加载房间信息失败，但不跳转，等待重试:', errorMsg)
      // 不调用 handleError，避免刷新时误跳转
      // 如果确实是房间不存在，用户可以通过离开按钮退出
      return false
    }
  }
}

// 连接 WebSocket
const connectWebSocket = () => {
  console.log('========== connectWebSocket() 被调用 ==========')
  console.log('当前状态:', {
    connecting: gameStore.connecting,
    connected: gameStore.connected,
    roomId: props.roomId,
    hasWs: !!gameStore.ws,
    wsReadyState: gameStore.ws?.readyState
  })
  
  if (gameStore.connecting || gameStore.connected) {
    console.warn('⚠ WebSocket 已在连接中或已连接，跳过连接')
    console.log('连接状态详情:', {
      connecting: gameStore.connecting,
      connected: gameStore.connected,
      wsReadyState: gameStore.ws?.readyState,
      wsUrl: gameStore.ws?.url
    })
    return
  }
  
  console.log('→ 设置连接状态为 connecting=true')
  gameStore.setConnecting(true)
  
  const token = localStorage.getItem('auth_token')
  if (!token) {
    console.error('✗ 无法连接 WebSocket: 缺少登录令牌')
    handleError('无法连接 WebSocket: 缺少登录令牌')
    return
  }
  console.log('✓ Token 存在，长度:', token.length)
  
  // 构建 WebSocket URL（使用动态地址）
  const wsBaseUrl = getWebSocketUrl(props.roomId)
  const wsUrl = `${wsBaseUrl}&token=${encodeURIComponent(token)}`
  
  console.log('→ 构建 WebSocket URL:', wsUrl.replace(/token=[^&]+/, 'token=***'))
  console.log('→ 创建 WebSocket 实例...')
  
  ws.value = new WebSocket(wsUrl)
  gameStore.setWebSocket(ws.value)
  
  console.log('✓ WebSocket 实例已创建，readyState:', ws.value.readyState)
  
  ws.value.onopen = () => {
    console.log('========== WebSocket onopen ==========')
    console.log('✓ WebSocket 连接已建立')
    console.log('连接详情:', {
      readyState: ws.value.readyState,
      url: ws.value.url?.replace(/token=[^&]+/, 'token=***'),
      roomId: props.roomId
    })
    gameStore.setConnected(true)
    gameStore.setConnecting(false)
    console.log('✓ 已更新连接状态: connected=true, connecting=false')
  }
  
  ws.value.onmessage = (event) => {
    try {
      const data = JSON.parse(event.data)
      console.log('========== WebSocket onmessage ==========')
      console.log('收到 WebSocket 消息:', {
        type: data.type,
        room_id: data.room_id,
        uid: data.uid,
        fullData: data
      })
      
      // 检查消息中是否包含错误
      if (data.type === 'error' || data.error) {
        const errorMsg = data.message || data.error || '服务器返回错误'
        console.error('✗ 收到错误消息:', errorMsg)
        handleError(errorMsg, data)
        return
      }
      
      console.log('→ 调用 handleGameMessage 处理消息...')
      handleGameMessage(data)
    } catch (err) {
      console.error('✗ 解析 WebSocket 消息失败:', {
        error: err,
        message: err.message,
        rawData: event.data
      })
      handleError('解析 WebSocket 消息失败: ' + (err.message || '未知错误'), err)
    }
  }
  
  ws.value.onerror = (error) => {
    console.error('========== WebSocket onerror ==========')
    console.error('✗ WebSocket 错误:', {
      error: error,
      readyState: ws.value?.readyState,
      url: ws.value?.url?.replace(/token=[^&]+/, 'token=***')
    })
    gameStore.setConnecting(false)
    gameStore.setConnected(false)
    console.log('✓ 已更新连接状态: connected=false, connecting=false')
    
    // WebSocket 错误通常会在 onclose 中处理，这里只记录
    // 但如果连接失败，可能需要立即处理
    if (ws.value && ws.value.readyState === WebSocket.CLOSED) {
      console.error('✗ WebSocket 已关闭，触发错误处理')
      handleError('WebSocket 连接失败，请检查网络连接', error)
    }
  }
  
  ws.value.onclose = (event) => {
    console.log('========== WebSocket onclose ==========')
    console.log('WebSocket 连接已关闭:', {
      code: event.code,
      reason: event.reason,
      wasClean: event.wasClean,
      isNormalClose: ws.value?._isNormalClose || event.code === 1000 || event.code === 1001
    })
    
    // 检查是否是正常关闭
    const isNormalClose = ws.value?._isNormalClose || event.code === 1000 || event.code === 1001
    
    ws.value = null
    gameStore.setWebSocket(null)
    gameStore.setConnected(false)
    gameStore.setConnecting(false)
    console.log('✓ 已清理连接状态和 WebSocket 实例')
    
    // 如果不是正常关闭，尝试重新连接（如果游戏正在进行）
    if (!isNormalClose) {
      // 检查游戏是否正在进行（有手牌或游戏状态存在）
      const gameInProgress = gameStore.handCards && gameStore.handCards.length > 0
      console.log('检查是否需要重连:', {
        isNormalClose: isNormalClose,
        gameInProgress: gameInProgress,
        handCardsLength: gameStore.handCards?.length || 0
      })
      
      if (gameInProgress) {
        console.log('→ 游戏进行中，将在3秒后尝试重新连接...')
        // 延迟3秒后尝试重新连接
        setTimeout(() => {
          console.log('→ 检查重连条件:', {
            connected: gameStore.connected,
            connecting: gameStore.connecting,
            handCardsLength: gameStore.handCards?.length || 0
          })
          if (!gameStore.connected && !gameStore.connecting) {
            console.log('→ 开始重新连接 WebSocket...')
            connectWebSocket()
          } else {
            console.log('⚠ 跳过重连: 已有连接或正在连接中')
          }
        }, 3000)
      } else {
        // 游戏未开始，直接报错
        const errorMsg = event.reason || `WebSocket 连接异常关闭 (代码: ${event.code})`
        console.error('✗ 游戏未开始，触发错误处理:', errorMsg)
        handleError(errorMsg, event)
      }
    } else {
      console.log('✓ 正常关闭，不进行重连')
    }
  }
  
  console.log('========== connectWebSocket() 完成 ==========')
}

// 将牌号转换为牌面信息
const getCardInfo = (cardNumber) => {
  if (cardNumber === 53) {
    return { rank: '小王', image: 53, suit: 'joker' }
  } else if (cardNumber === 54) {
    return { rank: '大王', image: 54, suit: 'joker' }
  }
  
  // 1-52 的牌：每4张为一个点数
  // 1-4: A, 5-8: 2, 9-12: 3, ..., 49-52: K
  const cardIndex = cardNumber - 1
  const rankIndex = Math.floor(cardIndex / 4)
  const suitIndex = cardIndex % 4
  
  const ranks = ['A', '2', '3', '4', '5', '6', '7', '8', '9', '10', 'J', 'Q', 'K']
  const suits = ['♠', '♥', '♣', '♦'] // 黑桃、红桃、梅花、方块
  
  return {
    rank: ranks[rankIndex],
    suit: suits[suitIndex],
    image: cardNumber,
    suitName: suitIndex === 0 ? 'spade' : suitIndex === 1 ? 'heart' : suitIndex === 2 ? 'club' : 'diamond'
  }
}

// 获取牌面图片路径
const getCardImage = (cardNumber) => {
  return new URL(`../assets/puker/${cardNumber}.png`, import.meta.url).href
}

// 底牌展示（左上角）
const bottomCards = computed(() => gameStore.bottomCards || [])

// 兼容兜底：避免热更新/缓存导致 store action 缺失时报错
const setBottomCardsSafe = (cards) => {
  if (typeof gameStore.setBottomCards === 'function') {
    gameStore.setBottomCards(cards)
  } else {
    gameStore.bottomCards = cards || []
  }
}

const setLandlordUidSafe = (uid) => {
  if (typeof gameStore.setLandlordUid === 'function') {
    gameStore.setLandlordUid(uid)
  } else {
    gameStore.landlordUid = uid || null
  }
}

// 判断玩家是否是地主
const isLandlord = (uid) => {
  return gameStore.landlordUid && uid && gameStore.landlordUid === uid
}

// 获取玩家身份文本
const getPlayerRole = (uid) => {
  if (!gameStore.landlordUid || !uid) {
    return '' // 未确定身份前不显示
  }
  return isLandlord(uid) ? '地主' : '农民'
}

// 获取玩家头像
const getPlayerAvatar = (uid) => {
  if (!gameStore.landlordUid || !uid) {
    // 未确定身份前，使用 npc 头像
    return npcAvatar
  }
  // 确定身份后，地主使用 landlord，农民使用 peasant
  return isLandlord(uid) ? landlordAvatar : peasantAvatar
}

// 获取玩家信息（根据位置）- 使用 gameStore 的 getter
const getPlayerInfo = (position) => {
  return gameStore.getPlayerInfo(position, userStore.userInfo)
}

// 右键菜单处理
const handlePlayerRightClick = (event, playerUid) => {
  // 不能对自己右键
  if (userStore.userInfo && playerUid === userStore.userInfo.uid) {
    return
  }
  
  event.preventDefault()
  event.stopPropagation()
  
  contextMenuTarget.value = playerUid
  contextMenuPosition.value = {
    x: event.clientX,
    y: event.clientY
  }
  showContextMenu.value = true
}

// 关闭右键菜单
const closeContextMenu = () => {
  showContextMenu.value = false
  contextMenuTarget.value = null
}

// 发送好友请求（复用 friend-page 的逻辑）
const handleSendFriendRequest = async () => {
  if (!contextMenuTarget.value) {
    return
  }
  
  try {
    await sendFriendRequest(contextMenuTarget.value)
    alert('好友请求发送成功')
    closeContextMenu()
  } catch (err) {
    console.error('发送好友请求失败:', err)
    alert(err.data?.message || err.message || '发送好友请求失败')
  }
}

// 根据UID获取玩家名字
const getPlayerNameByUid = (uid) => {
  if (!uid || !gameStore.room || !gameStore.room.player_ids) {
    return null
  }
  
  const playerIndex = gameStore.room.player_ids.findIndex(id => id === uid)
  if (playerIndex >= 0 && gameStore.room.player_names && gameStore.room.player_names[playerIndex]) {
    return gameStore.room.player_names[playerIndex]
  }
  
  if (playerIndex >= 0) {
    return `玩家${playerIndex + 1}`
  }
  
  return `玩家 ${uid}`
}

// 获取玩家的剩余手牌数
const getPlayerCardCount = (position) => {
  const playerInfo = getPlayerInfo(position)
  if (!playerInfo || !playerInfo.uid) return null
  // 如果是当前玩家，直接返回手牌数
  if (position === 0) {
    return gameStore.handCards.length
  }
  // 其他玩家从 playerCardCounts 中获取
  return gameStore.playerCardCounts[playerInfo.uid] || null
}

// 获取上次出牌的玩家名称
const getLastPlayedPlayerName = () => {
  if (!gameStore.lastPlayedUid) return null
  // 查找玩家信息
  for (let i = 0; i < 3; i++) {
    const playerInfo = getPlayerInfo(i)
    if (playerInfo && playerInfo.uid === gameStore.lastPlayedUid) {
      return playerInfo.name
    }
  }
  return '玩家'
}

// 切换选中的牌 - 使用 gameStore
const toggleCard = (index) => {
  gameStore.toggleCard(index)
}

// 出牌
const handlePlayCards = () => {
  if (gameStore.selectedCards.length === 0) {
    alert('请选择要出的牌')
    return
  }
  
  // 验证选中的索引是否有效
  const validIndices = gameStore.selectedCards.filter(idx => 
    idx >= 0 && idx < gameStore.handCards.length && gameStore.handCards[idx] !== undefined && gameStore.handCards[idx] !== null
  )
  
  if (validIndices.length !== gameStore.selectedCards.length) {
    console.error('出牌错误: 选中的牌索引无效', {
      selectedCards: gameStore.selectedCards,
      handCardsLength: gameStore.handCards.length,
      validIndices: validIndices
    })
    alert('出牌失败: 选中的牌索引无效，请重新选择')
    // 清除无效的选中状态
    gameStore.selectedCards = validIndices
    return
  }
  
  // 获取选中的牌值，并验证牌值是否有效（1-54）
  const cards = validIndices.map(idx => gameStore.handCards[idx]).filter(card => 
    card !== undefined && card !== null && card >= 1 && card <= 54
  ).sort((a, b) => a - b)
  
  if (cards.length !== validIndices.length) {
    console.error('出牌错误: 部分牌值无效', {
      selectedCards: gameStore.selectedCards,
      handCards: gameStore.handCards,
      cards: cards
    })
    alert('出牌失败: 部分牌值无效，请重新选择')
    return
  }
  
  // 验证是否有重复的牌（相同的牌值应该出现多次）
  console.log('出牌请求:', {
    selectedIndices: validIndices,
    cards: cards,
    handCards: gameStore.handCards,
    handCardsLength: gameStore.handCards.length
  })
  
  sendWebSocketMessage({
    type: 'game_action',
    action: 'play_cards',
    cards: cards
  })
  
  // 注意：不在这里移除手牌，等待后端返回 play_cards 成功消息后再移除
  // 如果后端验证失败，会发送 play_cards_failed 消息，此时不清除选中状态
}

// 不要/过
const handlePass = () => {
  sendWebSocketMessage({
    type: 'game_action',
    action: 'pass'
  })
}

// 提示（已删除，不再使用）

// 聊天输入框显示状态
const showChatInput = ref(false)
const chatMessage = ref('')
const playerChatBubbles = ref({}) // 存储每个玩家的聊天气泡 {uid: {message: string, timestamp: number, visible: boolean}}

// 聊天
const handleChat = () => {
  showChatInput.value = !showChatInput.value
  // 打开输入框后自动聚焦
  if (showChatInput.value) {
    setTimeout(() => {
      if (chatInputRef.value) {
        chatInputRef.value.focus()
      }
    }, 100)
  }
}

// 发送聊天消息
const sendChatMessage = () => {
  if (!chatMessage.value.trim()) {
    return
  }
  
  if (!gameStore.ws || gameStore.ws.readyState !== WebSocket.OPEN) {
    handleError('WebSocket 未连接，无法发送消息')
    return
  }
  
  const message = {
    type: 'chat',
    message: chatMessage.value.trim()
  }
  
  try {
    gameStore.ws.send(JSON.stringify(message))
    chatMessage.value = ''
    showChatInput.value = false
    console.log('✓ 聊天消息已发送')
  } catch (err) {
    handleError('发送聊天消息失败: ' + (err.message || '未知错误'), err)
  }
}

// 显示玩家聊天气泡
const showChatBubble = (uid, message) => {
  if (!uid || !message) return
  
  playerChatBubbles.value[uid] = {
    message: message,
    timestamp: Date.now(),
    visible: true
  }
  
  // 3秒后自动隐藏
  setTimeout(() => {
    if (playerChatBubbles.value[uid]) {
      playerChatBubbles.value[uid].visible = false
      // 再等0.5秒后删除，让动画完成
      setTimeout(() => {
        if (playerChatBubbles.value[uid]) {
          delete playerChatBubbles.value[uid]
        }
      }, 500)
    }
  }, 3000)
}

// 获取玩家聊天气泡
const getPlayerChatBubble = (uid) => {
  return playerChatBubbles.value[uid] || null
}

// 叫地主
const handleCallLandlord = () => {
  if (!gameStore.callLandlordPhase.active) {
    return
  }
  
  const currentScore = gameStore.callLandlordPhase.currentScore
  sendWebSocketMessage({
    type: 'call_landlord',
    room_id: props.roomId,
    score: currentScore
  })
}

// 不叫
const handleNoCall = () => {
  if (!gameStore.callLandlordPhase.active) {
    return
  }
  
  sendWebSocketMessage({
    type: 'call_landlord',
    room_id: props.roomId,
    score: 0
  })
}

// 获取当前玩家名字
const getCurrentPlayerName = () => {
  const currentPlayerUid = gameStore.callLandlordPhase.currentPlayerUid
  if (!currentPlayerUid) {
    return '等待中...'
  }
  
  if (!gameStore.room || !gameStore.room.player_ids) {
    return `玩家 ${currentPlayerUid}`
  }
  
  const playerIndex = gameStore.room.player_ids.findIndex(id => id === currentPlayerUid)
  if (playerIndex >= 0 && gameStore.room.player_names && gameStore.room.player_names[playerIndex]) {
    return gameStore.room.player_names[playerIndex]
  }
  
  if (playerIndex >= 0) {
    return `玩家${playerIndex + 1}`
  }
  
  return `玩家 ${currentPlayerUid}`
}

// 判断是否是我的回合（叫地主阶段或出牌阶段）
const isMyTurn = () => {
  if (!userStore.userInfo || !gameStore.callLandlordPhase.currentPlayerUid) {
    return false
  }
  // 叫地主阶段：需要 active 为 true
  if (gameStore.callLandlordPhase.active) {
    return gameStore.callLandlordPhase.currentPlayerUid === userStore.userInfo.uid
  }
  // 出牌阶段：有手牌且当前玩家是我
  if (gameStore.handCards.length > 0) {
    return gameStore.callLandlordPhase.currentPlayerUid === userStore.userInfo.uid
  }
  return false
}

// 判断是否是第一个玩家
const isFirstPlayer = () => {
  if (!gameStore.callLandlordPhase.active) {
    return false
  }
  return gameStore.callLandlordPhase.currentPlayerIndex === gameStore.callLandlordPhase.startPlayerIndex
}

// 判断是否有人叫过地主
const hasAnyCall = () => {
  if (!gameStore.callLandlordPhase.active) {
    return false
  }
  return gameStore.callLandlordPhase.playerScores.some(score => score > 0)
}

// 排序手牌
const handleSortCards = () => {
  // 如果 store 方法存在，使用 store 方法
  if (typeof gameStore.sortHandCards === 'function') {
    gameStore.sortHandCards()
    return
  }
  
  // 备用方案：直接在这里排序（如果 store 方法因缓存问题不可用）
  console.warn('使用备用排序方案')
  if (gameStore.handCards && gameStore.handCards.length > 0) {
    const selectedCardValues = gameStore.selectedCards.map(idx => gameStore.handCards[idx])
    
    // 获取牌的点数
    const getCardRank = (cardNumber) => {
      if (cardNumber === 53) return 14 // 小王
      if (cardNumber === 54) return 15 // 大王
      return Math.floor((cardNumber - 1) / 4) + 1 // A=1, 2=2, ..., K=13
    }
    
    // 按点数从大到小排序
    gameStore.handCards.sort((a, b) => {
      const rankA = getCardRank(a)
      const rankB = getCardRank(b)
      return rankB - rankA // 从大到小
    })
    
    // 重新计算选中牌的索引
    gameStore.selectedCards = selectedCardValues
      .map(cardValue => gameStore.handCards.findIndex(card => card === cardValue))
      .filter(idx => idx !== -1)
  }
}

// 处理游戏消息
const handleGameMessage = (data) => {
  // 检查是否是错误消息
  if (data.type === 'error' || data.error) {
    const errorMsg = data.message || data.error || '服务器返回错误'
    handleError(errorMsg, data)
    return
  }
  
  if (data.type === 'game_hand') {
    console.log('========== 处理 game_hand 消息 ==========')
    console.log('消息详情:', {
      uid: data.uid,
      currentUid: userStore.userInfo?.uid,
      cardsLength: data.cards?.length || 0,
      hasPhase: !!data.phase,
      phase: data.phase
    })
    
    // 收到手牌（可能是新游戏开始，也可能是重新连接后恢复状态）
    if (!userStore.userInfo || (data.uid && data.uid !== userStore.userInfo.uid)) {
      console.warn('⚠ 忽略非本人的手牌消息', {
        messageUid: data.uid,
        currentUid: userStore.userInfo?.uid,
        hasUserInfo: !!userStore.userInfo
      })
    } else {
      console.log('→ 保存手牌到 gameStore')
      console.log('保存前手牌数:', gameStore.handCards?.length || 0)
      gameStore.setHandCards(data.cards || [])
      handReceived.value = true
      console.log('✓ 手牌已保存:', {
        length: gameStore.handCards.length,
        cards: gameStore.handCards
      })
      console.log('✓ handReceived 已设置为 true')
      
      // 更新玩家金币信息（如果消息中包含）
      if (data.player_uids && data.player_moneys) {
        console.log('→ 更新玩家金币信息')
        data.player_uids.forEach((uid, index) => {
          if (data.player_moneys[index] !== undefined) {
            const money = parseInt(data.player_moneys[index]) || 0
            gameStore.playerMoneys[uid] = money
            console.log(`✓ 玩家 ${uid} 金币: ${money}`)
          }
        })
      }
      
      // 如果包含游戏状态信息（重新连接），恢复游戏状态
      if (data.phase) {
        console.log('========== 检测到游戏状态信息，开始恢复 ==========')
        console.log('游戏状态数据:', {
          phase: data.phase,
          current_player_uid: data.current_player_uid,
          current_player_index: data.current_player_index,
          remaining_seconds: data.remaining_seconds,
          hasBottomCards: !!(data.bottom_cards && data.bottom_cards.length > 0),
          hasLastPlayedCards: !!(data.last_played_cards && data.last_played_cards.length > 0),
          hasPlayerCardCounts: !!data.player_card_counts
        })
        
        if (data.phase === 'call_landlord') {
          console.log('→ 恢复叫地主阶段状态')
          const phaseData = {
            active: true,
            currentPlayerUid: data.current_player_uid,
            currentPlayerIndex: data.current_player_index,
            currentRound: data.current_round || 1,
            currentScore: data.current_score || 1,
            remainingSeconds: data.remaining_seconds || 20,
            totalSeconds: data.total_seconds || 20,
            playerScores: data.player_scores || [0, 0, 0]
          }
          console.log('恢复数据:', phaseData)
          gameStore.setCallLandlordPhase(phaseData)
          console.log('✓ 叫地主阶段状态已恢复')
        } else if (data.phase === 'playing') {
          console.log('→ 恢复出牌阶段状态')
          const phaseData = {
            active: false,
            currentPlayerUid: data.current_player_uid,
            currentPlayerIndex: data.current_player_index,
            remainingSeconds: data.remaining_seconds || 20,
            totalSeconds: data.total_seconds || 20
          }
          console.log('恢复数据:', phaseData)
          gameStore.setCallLandlordPhase(phaseData)
          console.log('✓ 出牌阶段基础状态已恢复')
          
          // 恢复底牌信息
          if (data.landlord_uid) {
            console.log('→ 恢复地主信息:', data.landlord_uid)
            setLandlordUidSafe(data.landlord_uid)
            console.log('✓ 地主UID已恢复:', gameStore.landlordUid)
          }
          if (data.bottom_cards && data.bottom_cards.length > 0) {
            console.log('→ 恢复底牌:', data.bottom_cards)
            setBottomCardsSafe(data.bottom_cards)
            console.log('✓ 底牌已恢复:', gameStore.bottomCards)
          }
          
          // 恢复上次出牌信息
          if (data.last_played_cards && data.last_played_cards.length > 0) {
            console.log('→ 恢复上次出牌:', {
              cards: data.last_played_cards,
              uid: data.last_played_uid
            })
            gameStore.setLastPlayedCards(data.last_played_cards, data.last_played_uid)
            console.log('✓ 上次出牌已恢复:', {
              cards: gameStore.lastPlayedCards,
              uid: gameStore.lastPlayedUid
            })
          }
          
          // 恢复玩家手牌数
          if (data.player_card_counts) {
            console.log('→ 恢复玩家手牌数:', data.player_card_counts)
            Object.keys(data.player_card_counts).forEach(uid => {
              const count = data.player_card_counts[uid]
              console.log(`  玩家 ${uid}: ${count} 张`)
              gameStore.setPlayerCardCount(parseInt(uid), count)
            })
            console.log('✓ 玩家手牌数已恢复:', gameStore.playerCardCounts)
          }
          
          console.log('✓ 出牌阶段完整状态已恢复')
        }
        console.log('========== 游戏状态恢复完成 ==========')
      } else {
        console.log('→ 新游戏开始（无 phase 字段）')
      }
    }
    
    // 发送手牌接收ACK，告知后端可以开始叫地主倒计时（如果是新游戏）
    console.log('→ 发送 hand_received_ack 消息...')
    sendWebSocketMessage({
      type: 'hand_received_ack',
      room_id: props.roomId
    })
    console.log('✓ hand_received_ack 消息已发送')
    console.log('========== game_hand 消息处理完成 ==========')
  } else if (data.type === 'call_landlord_phase_start') {
    // 叫地主阶段开始
    console.log('叫地主阶段开始:', data)
    gameStore.setCallLandlordPhase({
      active: true,
      currentPlayerUid: data.start_player_uid,
      currentPlayerIndex: data.start_player_index,
      startPlayerIndex: data.start_player_index,
      currentRound: data.current_round || 1,
      currentScore: data.current_score || 1,
      remainingSeconds: data.remaining_seconds || 20,
      totalSeconds: 20,
      playerScores: data.player_scores || [0, 0, 0]
    })
  } else if (data.type === 'call_landlord') {
    // 玩家叫分/不叫
    console.log('玩家叫分:', data)
    if (data.player_scores) {
      gameStore.setCallLandlordPhase({
        playerScores: data.player_scores,
        currentRound: data.round || gameStore.callLandlordPhase.currentRound
      })
    }
  } else if (data.type === 'player_offline') {
    // 有玩家离线（但游戏继续）
    console.warn('玩家离线:', data)
    const offlinePlayerName = getPlayerNameByUid(data.uid) || `玩家 ${data.uid}`
    console.log(`${offlinePlayerName} 离线，游戏将继续进行`)
    // 不显示弹窗，只在控制台记录，游戏可以继续进行
  } else if (data.type === 'next_player_turn') {
    // 轮到下一个玩家（可能是叫地主阶段或出牌阶段）
    console.log('========== 处理 next_player_turn 消息 ==========')
    console.log('消息详情:', {
      current_player_uid: data.current_player_uid,
      current_player_index: data.current_player_index,
      phase: data.phase,
      must_play: data.must_play,
      clear_last_played: data.clear_last_played
    })
    
    // 判断阶段：优先使用 phase 字段，其次使用 current_round/current_score（叫地主阶段特有）
    const isPlayingPhase = data.phase === 'playing'
    const isCallLandlordPhase = data.phase !== 'playing' && (data.current_round !== undefined || data.current_score !== undefined)
    
    if (isPlayingPhase) {
      // 出牌阶段的玩家轮换
      gameStore.setCallLandlordPhase({
        active: false,
        currentPlayerUid: data.current_player_uid,
        currentPlayerIndex: data.current_player_index,
        remainingSeconds: data.remaining_seconds || 20,
        totalSeconds: data.total_seconds || 20
      })
      
      // 检查是否必须出牌（不能跳过）
      const isMyTurn = data.current_player_uid === userStore.userInfo?.uid
      if (isMyTurn && data.must_play) {
        console.log('→ 当前玩家必须出牌，不能跳过')
        gameStore.setMustPlay(true)
      } else {
        console.log('→ 当前玩家可以跳过')
        gameStore.setMustPlay(false)
      }
      
      // 如果后端发送了 clear_last_played 标志，清除上次出牌显示
      if (data.clear_last_played) {
        console.log('→ 清除上次出牌显示')
        gameStore.setLastPlayedCards([], null)
      }
    } else if (isCallLandlordPhase) {
      // 叫地主阶段的玩家轮换（确保 active 为 true）
      gameStore.setCallLandlordPhase({
        active: true,  // 明确设置为 true
        currentPlayerUid: data.current_player_uid,
        currentPlayerIndex: data.current_player_index,
        currentRound: data.current_round,
        currentScore: data.current_score,
        remainingSeconds: data.remaining_seconds || 20,
        playerScores: data.player_scores || gameStore.callLandlordPhase.playerScores
      })
    } else {
      // 无法明确判断阶段，保持当前状态（但更新玩家和倒计时信息）
      gameStore.setCallLandlordPhase({
        currentPlayerUid: data.current_player_uid,
        currentPlayerIndex: data.current_player_index,
        remainingSeconds: data.remaining_seconds || 20,
        totalSeconds: data.total_seconds || 20
      })
    }
  } else if (data.type === 'timer_update') {
    // 倒计时更新（可能是在叫地主阶段或出牌阶段）
    console.log('倒计时更新:', data)
    
    // 判断阶段：优先使用 phase 字段，其次使用 current_round/current_score（叫地主阶段特有）
    const isPlayingPhase = data.phase === 'playing'
    const isCallLandlordPhase = data.phase !== 'playing' && (data.current_round !== undefined || data.current_score !== undefined)
    
    if (isPlayingPhase) {
      // 出牌阶段的倒计时更新
      gameStore.setCallLandlordPhase({
        active: false,
        currentPlayerUid: data.current_player_uid || gameStore.callLandlordPhase.currentPlayerUid,
        currentPlayerIndex: data.current_player_index !== undefined ? data.current_player_index : gameStore.callLandlordPhase.currentPlayerIndex,
        remainingSeconds: data.remaining_seconds !== undefined ? data.remaining_seconds : gameStore.callLandlordPhase.remainingSeconds,
        totalSeconds: data.total_seconds !== undefined ? data.total_seconds : gameStore.callLandlordPhase.totalSeconds
      })
    } else if (isCallLandlordPhase) {
      // 叫地主阶段的倒计时更新（确保 active 为 true）
      const phaseUpdate = {
        active: true,  // 明确设置为 true
        remainingSeconds: data.remaining_seconds !== undefined ? data.remaining_seconds : (gameStore.callLandlordPhase.remainingSeconds !== undefined ? gameStore.callLandlordPhase.remainingSeconds : 20),
        totalSeconds: data.total_seconds !== undefined ? data.total_seconds : (gameStore.callLandlordPhase.totalSeconds !== undefined ? gameStore.callLandlordPhase.totalSeconds : 20),
        currentRound: data.current_round !== undefined ? data.current_round : gameStore.callLandlordPhase.currentRound,
        currentScore: data.current_score !== undefined ? data.current_score : gameStore.callLandlordPhase.currentScore,
        currentPlayerIndex: data.current_player_index !== undefined ? data.current_player_index : gameStore.callLandlordPhase.currentPlayerIndex,
        currentPlayerUid: data.current_player_uid || gameStore.callLandlordPhase.currentPlayerUid,
        playerScores: data.player_scores || gameStore.callLandlordPhase.playerScores || [0, 0, 0]
      }
      console.log('更新叫地主阶段状态:', phaseUpdate)
      gameStore.setCallLandlordPhase(phaseUpdate)
      console.log('更新后的状态:', gameStore.callLandlordPhase)
    } else {
      // 无法明确判断阶段，保持当前 active 状态（但更新倒计时信息）
      gameStore.setCallLandlordPhase({
        currentPlayerUid: data.current_player_uid || gameStore.callLandlordPhase.currentPlayerUid,
        currentPlayerIndex: data.current_player_index !== undefined ? data.current_player_index : gameStore.callLandlordPhase.currentPlayerIndex,
        remainingSeconds: data.remaining_seconds !== undefined ? data.remaining_seconds : gameStore.callLandlordPhase.remainingSeconds,
        totalSeconds: data.total_seconds !== undefined ? data.total_seconds : gameStore.callLandlordPhase.totalSeconds
      })
    }
  } else if (data.type === 'landlord_determined') {
    // 地主确定
    console.log('地主确定:', data)
    gameStore.setCallLandlordPhase({
      active: false,
      playerScores: data.player_scores || [0, 0, 0]
    })
    setLandlordUidSafe(data.landlord_uid)
    alert(`地主确定：玩家 ${data.landlord_uid}，分数：${data.landlord_score}`)
  } else if (data.type === 'playing_phase_start') {
    // 出牌阶段开始
    console.log('出牌阶段开始:', data)
    // 更新当前玩家和倒计时信息（用于顶部倒计时显示）
    gameStore.setCallLandlordPhase({
      active: false,  // 叫地主阶段已结束
      currentPlayerUid: data.current_player_uid,
      currentPlayerIndex: data.current_player_index,
      remainingSeconds: data.remaining_seconds || 20,
      totalSeconds: data.total_seconds || 20
    })
  } else if (data.type === 'play_cards') {
    // 玩家出牌成功
    console.log('========== 处理 play_cards 消息 ==========')
    console.log('玩家出牌:', data)
    
    // 更新上次出牌信息
    const playedCards = data.cards || []
    if (playedCards.length > 0) {
      gameStore.setLastPlayedCards(playedCards, data.uid)
    }
    
    // 更新玩家手牌数（如果后端有发送）
    if (data.player_card_count !== undefined && data.uid) {
      gameStore.setPlayerCardCount(data.uid, data.player_card_count)
    }
    
    // 如果是我出的牌，从手牌中移除
    if (data.uid === userStore.userInfo.uid) {
      // 出牌成功后，清除 mustPlay 状态（因为已经出牌了）
      gameStore.setMustPlay(false)
      console.log('→ 出牌成功，清除 mustPlay 状态')
      // 根据后端返回的牌，从手牌中移除
      const playedCards = data.cards || []
      if (playedCards.length > 0) {
        // 统计要移除的牌的数量
        const cardCount = {}
        playedCards.forEach(card => {
          cardCount[card] = (cardCount[card] || 0) + 1
        })
        
        // 从手牌中移除对应数量的牌
        const newHandCards = []
        const handCardCount = {}  // 用于跟踪每张牌已移除的数量
        
        gameStore.handCards.forEach(card => {
          if (cardCount[card] && (handCardCount[card] || 0) < cardCount[card]) {
            // 需要移除这张牌
            handCardCount[card] = (handCardCount[card] || 0) + 1
          } else {
            // 保留这张牌
            newHandCards.push(card)
          }
        })
        
        gameStore.setHandCards(newHandCards)
        // 清空选中状态
        if (typeof gameStore.clearSelectedCards === 'function') {
          gameStore.clearSelectedCards()
        } else {
          gameStore.selectedCards = []
        }
        console.log('出牌成功，已从手牌中移除，剩余手牌数:', newHandCards.length)
      }
    }
    
    // 更新游戏状态（如果后端有发送 next_player_turn 消息，这里可能不需要额外处理）
  } else if (data.type === 'play_cards_failed') {
    // 出牌失败
    console.warn('出牌失败:', data)
    const errorMsg = data.message || '出牌失败，请检查牌型是否正确'
    alert(errorMsg)
    // 不清除选中状态，让玩家可以重新选择
  } else if (data.type === 'bottom_cards') {
    // 底牌（现在后端会广播给所有玩家）
    console.log('收到底牌:', data)
    const cards = data.cards || []
    setBottomCardsSafe(cards)
    if (data.landlord_uid) {
      setLandlordUidSafe(data.landlord_uid)
    }

    // 注意：后端已经将底牌添加到地主的手牌中，并会发送更新后的手牌（game_hand消息）
    // 所以这里不需要再手动添加底牌到手牌中
    // 如果后端发送了 game_hand 消息，手牌会自动更新
  } else if (data.type === 'reshuffle_cards') {
    // 重新洗牌
    console.log('重新洗牌:', data)
    alert('所有玩家都选择不叫，重新洗牌中...')
    gameStore.setCallLandlordPhase({
      active: false,
      playerScores: [0, 0, 0]
    })
    // 清空旧手牌与选择，等待后端重新发牌(game_hand)与重新开始叫地主(call_landlord_phase_start)
    gameStore.setHandCards([])
    handReceived.value = false
    setBottomCardsSafe([])
    setLandlordUidSafe(null)
    if (typeof gameStore.clearSelectedCards === 'function') {
      gameStore.clearSelectedCards()
    } else {
      gameStore.selectedCards = []
    }
    // 等待后端重新发牌和重新开始叫地主阶段
    // 后端会发送新的 game_hand 和 call_landlord_phase_start 消息
  } else if (data.type === 'game_over') {
    // 游戏结束
    console.log('游戏结束:', data)
    // 初始化投票信息
    data.vote_count = 0
    data.total_players = 3
    data.all_voted = false
    gameStore.setGameOver(data)
    
    // 更新当前玩家的金币（如果游戏结束消息中包含当前玩家的金币）
    if (data.player_uids && data.player_moneys && userStore.userInfo) {
      const currentPlayerIndex = data.player_uids.findIndex(uid => uid === userStore.userInfo.uid)
      if (currentPlayerIndex !== -1 && data.player_moneys[currentPlayerIndex] !== undefined) {
        const newMoney = parseInt(data.player_moneys[currentPlayerIndex]) || 0
        if (userStore.userInfo) {
          userStore.userInfo.money = newMoney
        }
      }
    }
  } else if (data.type === 'continue_game_vote') {
    // 继续游戏投票更新
    console.log('继续游戏投票更新:', data)
    // 更新投票状态显示
    if (gameStore.gameOver) {
      // 更新游戏结束对话框中的投票信息
      gameStore.gameOver.vote_count = data.vote_count || 0
      gameStore.gameOver.total_players = data.total_players || 3
      gameStore.gameOver.all_voted = data.all_voted || false
      
      // 如果所有人都投票了，清除游戏结束状态（新游戏即将开始）
      if (data.all_voted) {
        gameStore.clearGameOver()
      }
    }
  } else if (data.type === 'player_exited_game') {
    // 有玩家退出游戏
    console.log('玩家退出游戏:', data)
    alert(`玩家 ${data.exited_uid} 已退出游戏，剩余 ${data.remaining_players} 名玩家`)
  } else if (data.type === 'back_to_room') {
    // 返回房间等待状态
    console.log('返回房间:', data)
    alert(data.message || '已返回房间等待状态')
    // 清除游戏结束状态
    gameStore.clearGameOver()
    // 重置游戏状态
    gameStore.reset()
    // 跳转回房间页面（保留房间ID）
    emit('back-to-room')
  } else if (data.type === 'game_exit_success') {
    // 退出游戏成功
    console.log('退出游戏成功:', data)
    // 清除游戏结束状态
    gameStore.clearGameOver()
    // 重置游戏状态
    gameStore.reset()
    // 跳转回大厅
    emit('leave-game')
  } else if (data.type === 'game_state') {
    // 游戏状态更新
    gameStore.setGameState(data)
    console.log('游戏状态更新:', data)
  } else if (data.type === 'chat') {
    // 游戏内聊天
    console.log('游戏内聊天:', data)
    if (data.uid && data.message) {
      // 在对应玩家的角色栏上显示聊天气泡
      showChatBubble(data.uid, data.message)
    }
  } else if (data.type === 'pong') {
    // 心跳响应
    console.log('收到心跳响应')
  } else {
    console.log('未知消息类型:', data.type, data)
  }
}

// 发送 WebSocket 消息
const sendWebSocketMessage = (message) => {
  if (!gameStore.ws || gameStore.ws.readyState !== WebSocket.OPEN) {
    handleError('WebSocket 未连接，无法发送消息')
    return false
  }
  
  try {
    gameStore.ws.send(JSON.stringify(message))
    return true
  } catch (err) {
    handleError('发送 WebSocket 消息失败: ' + (err.message || '未知错误'), err)
    return false
  }
}

// 继续游戏（重新开始一局）
const handleContinueGame = () => {
  console.log('继续游戏')
  
  // 发送继续游戏消息给后端
  const message = {
    type: 'game_action',
    action: 'continue_game'
  }
  
  if (sendWebSocketMessage(message)) {
    console.log('✓ 继续游戏消息已发送')
  } else {
    console.error('✗ 发送继续游戏消息失败')
    alert('发送继续游戏请求失败，请重试')
  }
}

// 退出游戏（游戏结束后退出）
const handleExitGame = () => {
  console.log('退出游戏')
  
  // 发送退出游戏消息给后端
  const message = {
    type: 'game_action',
    action: 'exit_game'
  }
  
  if (sendWebSocketMessage(message)) {
    console.log('✓ 退出游戏消息已发送')
    // 等待后端返回 game_exit_success 消息后处理
  } else {
    console.error('✗ 发送退出游戏消息失败')
    alert('发送退出游戏请求失败，请重试')
  }
}

// 离开游戏（正常离开，不触发错误处理）
const handleLeaveGame = () => {
  // 清除游戏结束状态
  gameStore.clearGameOver()
  
  // 标记为正常关闭，避免触发错误处理
  if (gameStore.ws) {
    // 设置一个标记，表示这是正常关闭
    gameStore.ws._isNormalClose = true
    gameStore.ws.close(1000, '用户主动离开')
    gameStore.setWebSocket(null)
  }
  gameStore.reset()
  emit('leave-game')
}

onMounted(async () => {
  console.log('========== GamePage onMounted 开始 ==========')
  console.log('组件参数:', {
    roomId: props.roomId,
    roomIdType: typeof props.roomId
  })
  
  // 检查是否是重新连接（如果已有手牌，说明是重新连接，不要重置）
  const isReconnecting = gameStore.handCards && gameStore.handCards.length > 0
  console.log('检查是否重新连接:', {
    isReconnecting: isReconnecting,
    handCardsLength: gameStore.handCards?.length || 0,
    handCards: gameStore.handCards
  })
  
  if (!isReconnecting) {
    // 完全重置所有游戏状态（防止上个房间的状态残留）
    console.log('→ 重置所有游戏状态，准备进入新房间或重新连接')
    console.log('重置前状态:', {
      handCardsLength: gameStore.handCards?.length || 0,
      connected: gameStore.connected,
      connecting: gameStore.connecting
    })
    gameStore.reset()
    handReceived.value = false
    
    // 确保手牌也被清空（防止残留数据影响阶段判断）
    gameStore.setHandCards([])
    console.log('✓ 游戏状态已重置')
  } else {
    console.log('→ 检测到重新连接，保留现有游戏状态')
    console.log('保留的状态:', {
      handCardsLength: gameStore.handCards.length,
      callLandlordPhase: gameStore.callLandlordPhase,
      landlordUid: gameStore.landlordUid,
      bottomCardsLength: gameStore.bottomCards?.length || 0
    })
    // 即使有手牌，也要重置 handReceived，因为需要重新接收确认
    handReceived.value = false
    console.log('✓ handReceived 已重置为 false')
  }
  
  // 确保 WebSocket 连接已关闭（重新连接前先关闭旧连接）
  if (gameStore.ws) {
    console.log('→ 检测到已有 WebSocket 连接，准备关闭')
    console.log('旧连接状态:', {
      readyState: gameStore.ws.readyState,
      url: gameStore.ws.url?.replace(/token=[^&]+/, 'token=***')
    })
    try {
      gameStore.ws.close()
      console.log('✓ 旧 WebSocket 连接已关闭')
    } catch (e) {
      console.warn('⚠ 关闭旧 WebSocket 连接时出错:', e)
    }
    gameStore.setWebSocket(null)
    console.log('✓ WebSocket 实例已清空')
  } else {
    console.log('✓ 没有旧的 WebSocket 连接')
  }
  
  // 确保连接状态已重置（准备重新连接）
  gameStore.setConnected(false)
  gameStore.setConnecting(false)
  console.log('✓ 连接状态已重置: connected=false, connecting=false')
  
  // 加载用户信息（如果还没有加载）
  if (!userStore.userInfo) {
    try {
      console.log('→ 加载用户信息...')
      await userStore.loadUserInfo()
      console.log('✓ 用户信息加载成功:', {
        uid: userStore.userInfo?.uid,
        name: userStore.userInfo?.name
      })
    } catch (err) {
      const errorMsg = err.message || '获取用户信息失败'
      console.error('✗ 加载用户信息失败:', {
        error: err,
        status: err.status,
        message: errorMsg
      })
      if (err.status === 401) {
        handleError('登录已过期，请重新登录', err)
        emit('token-expired')
      } else {
        handleError(errorMsg, err)
      }
      return // 如果获取用户信息失败，不再继续
    }
  } else {
    console.log('✓ 用户信息已存在:', {
      uid: userStore.userInfo.uid,
      name: userStore.userInfo.name
    })
  }
  
  try {
    console.log('→ 加载房间信息...')
    const roomInfoLoaded = await loadRoomInfo()
    console.log('房间信息加载结果:', {
      success: roomInfoLoaded,
      roomId: props.roomId
    })
    
    if (roomInfoLoaded) {
      console.log('✓ 房间信息加载成功，准备连接 WebSocket')
      // 确保在连接前状态正确
      if (gameStore.connecting || gameStore.connected) {
        console.warn('⚠ 检测到已有连接状态，重置后重新连接')
        console.log('异常状态:', {
          connecting: gameStore.connecting,
          connected: gameStore.connected,
          hasWs: !!gameStore.ws
        })
        gameStore.setConnected(false)
        gameStore.setConnecting(false)
        if (gameStore.ws) {
          gameStore.ws.close()
          gameStore.setWebSocket(null)
        }
        console.log('✓ 异常状态已清理')
      }
      console.log('→ 调用 connectWebSocket()...')
      connectWebSocket()
    } else {
      console.error('✗ 房间信息加载失败，无法连接 WebSocket')
    }
  } catch (err) {
    // loadRoomInfo 中的错误已经在 handleError 中处理
    console.error('✗ 初始化游戏失败:', {
      error: err,
      message: err.message,
      stack: err.stack
    })
  }
  
  // 监听点击事件，关闭右键菜单
  const handleClickOutside = (event) => {
    if (showContextMenu.value) {
      closeContextMenu()
    }
  }
  
  document.addEventListener('click', handleClickOutside)
  
  // 在组件卸载时移除事件监听
  onBeforeUnmount(() => {
    document.removeEventListener('click', handleClickOutside)
  })
  
  console.log('========== GamePage onMounted 完成 ==========')
})

onBeforeUnmount(() => {
  console.log('GamePage onBeforeUnmount: 清理资源')
  
  // 关闭右键菜单
  closeContextMenu()
  
  // 关闭 WebSocket 连接
  if (gameStore.ws) {
    try {
      gameStore.ws.close()
    } catch (e) {
      console.warn('关闭 WebSocket 连接时出错:', e)
    }
    gameStore.setWebSocket(null)
  }
  
  // 重置连接状态
  gameStore.setConnected(false)
  gameStore.setConnecting(false)
  
  // 完全重置游戏状态（确保下次进入时是干净的状态）
  gameStore.reset()
  handReceived.value = false
})

// 监听 roomId 变化，如果切换房间则重置状态并重新初始化
watch(() => props.roomId, (newRoomId, oldRoomId) => {
  if (newRoomId && newRoomId !== oldRoomId) {
    console.log('检测到房间ID变化，重置状态并重新初始化', { oldRoomId, newRoomId })
    
    // 完全重置所有游戏状态
    gameStore.reset()
    handReceived.value = false
    
    // 关闭旧的 WebSocket 连接
    if (gameStore.ws) {
      try {
        gameStore.ws.close()
      } catch (e) {
        console.warn('关闭旧 WebSocket 连接时出错:', e)
      }
      gameStore.setWebSocket(null)
    }
    
    // 重置连接状态
    gameStore.setConnected(false)
    gameStore.setConnecting(false)
    
    // 重新加载房间信息并连接 WebSocket
    loadRoomInfo().then(roomInfoLoaded => {
      if (roomInfoLoaded) {
        connectWebSocket()
      }
    }).catch(err => {
      console.error('切换房间时加载房间信息失败:', err)
      handleError('切换房间失败: ' + (err.message || '未知错误'), err)
    })
  }
}, { immediate: false })
</script>

<template>
  <div class="game-container">
    <!-- 游戏主区域 -->
    <div class="game-main-area">
      <!-- 正上方：底牌展示和计时器信息 -->
      <div class="top-info-bar">
        <!-- 底牌展示（所有玩家可见） -->
        <div class="bottom-cards-panel" v-if="bottomCards.length === 3">
          <div class="bottom-cards-title">底牌</div>
          <div class="bottom-cards-list">
            <img
              v-for="(c, idx) in bottomCards"
              :key="idx"
              class="bottom-card-img"
              :src="getCardImage(c)"
              :alt="`底牌${idx + 1}`"
            />
          </div>
        </div>
        
        <!-- 计时器信息块（叫地主阶段或出牌阶段都显示） -->
        <div class="top-timer-bar" v-if="(gameStore.callLandlordPhase.active || (gameStore.callLandlordPhase.remainingSeconds !== undefined && gameStore.callLandlordPhase.remainingSeconds >= 0)) && gameStore.callLandlordPhase.currentPlayerUid">
          <div class="timer-info">
            <div class="timer-text-large">{{ gameStore.callLandlordPhase.remainingSeconds || 0 }}</div>
            <div class="timer-label-small">秒</div>
          </div>
          <div class="current-player-info">
            <div class="current-player-row">
              <span class="current-player-label">当前玩家：</span>
              <span class="current-player-name">{{ getCurrentPlayerName() || '等待中...' }}</span>
            </div>
            <div class="round-info" v-if="gameStore.callLandlordPhase.active && gameStore.callLandlordPhase.currentRound > 0">第 {{ gameStore.callLandlordPhase.currentRound }} 轮</div>
            <div class="round-info" v-else-if="!gameStore.callLandlordPhase.active && gameStore.handCards.length > 0">出牌阶段</div>
          </div>
        </div>
      </div>

      <!-- 左上玩家 -->
      <div class="player-panel player-left" v-if="getPlayerInfo(1)" @contextmenu.prevent="handlePlayerRightClick($event, getPlayerInfo(1).uid)">
        <div class="player-avatar">
          <img v-if="getPlayerInfo(1)" :src="getPlayerAvatar(getPlayerInfo(1).uid)" :alt="getPlayerInfo(1).name" class="avatar-img" />
        </div>
        <div class="player-info">
          <div class="player-badge" :class="{'badge-landlord': isLandlord(getPlayerInfo(1).uid), 'badge-peasant': !isLandlord(getPlayerInfo(1).uid) && gameStore.landlordUid}" v-if="getPlayerRole(getPlayerInfo(1).uid)">{{ getPlayerRole(getPlayerInfo(1).uid) }}</div>
          <div class="player-name">{{ getPlayerInfo(1).name }}</div>
          <div class="player-level">17</div>
          <div class="player-money">💰 {{ getPlayerInfo(1) ? gameStore.getPlayerMoney(getPlayerInfo(1).uid, userStore.userInfo) : 0 }}</div>
          <div class="player-cards-count" v-if="getPlayerCardCount(1) !== null">
            剩余手牌: {{ getPlayerCardCount(1) }} 张
          </div>
        </div>
        <!-- 聊天气泡 -->
        <div class="chat-bubble" v-if="getPlayerChatBubble(getPlayerInfo(1).uid) && getPlayerChatBubble(getPlayerInfo(1).uid).visible" :class="{'bubble-enter': getPlayerChatBubble(getPlayerInfo(1).uid)?.visible}">
          <div class="chat-bubble-content">{{ getPlayerChatBubble(getPlayerInfo(1).uid)?.message }}</div>
        </div>
      </div>

      <!-- 右上玩家 -->
      <div class="player-panel player-right" v-if="getPlayerInfo(2)" @contextmenu.prevent="handlePlayerRightClick($event, getPlayerInfo(2).uid)">
        <div class="player-avatar">
          <img v-if="getPlayerInfo(2)" :src="getPlayerAvatar(getPlayerInfo(2).uid)" :alt="getPlayerInfo(2).name" class="avatar-img" />
        </div>
        <div class="player-info">
          <div class="player-badge" :class="{'badge-landlord': isLandlord(getPlayerInfo(2).uid), 'badge-peasant': !isLandlord(getPlayerInfo(2).uid) && gameStore.landlordUid}" v-if="getPlayerRole(getPlayerInfo(2).uid)">{{ getPlayerRole(getPlayerInfo(2).uid) }}</div>
          <div class="player-name">{{ getPlayerInfo(2).name }}</div>
          <div class="player-level">17</div>
          <div class="player-money">💰 {{ getPlayerInfo(2) ? gameStore.getPlayerMoney(getPlayerInfo(2).uid, userStore.userInfo) : 0 }}</div>
          <div class="player-cards-count" v-if="getPlayerCardCount(2) !== null">
            剩余手牌: {{ getPlayerCardCount(2) }} 张
          </div>
        </div>
        <!-- 聊天气泡 -->
        <div class="chat-bubble" v-if="getPlayerChatBubble(getPlayerInfo(2).uid) && getPlayerChatBubble(getPlayerInfo(2).uid).visible" :class="{'bubble-enter': getPlayerChatBubble(getPlayerInfo(2).uid)?.visible}">
          <div class="chat-bubble-content">{{ getPlayerChatBubble(getPlayerInfo(2).uid)?.message }}</div>
        </div>
      </div>

      <!-- 胜利对话框（遮罩层） -->
      <div class="game-over-overlay" v-if="gameStore.gameOver">
        <div class="game-over-dialog">
          <div class="game-over-title" :class="{'landlord-won': gameStore.gameOver.landlord_won, 'farmer-won': !gameStore.gameOver.landlord_won}">
            {{ gameStore.gameOver.landlord_won ? '🎉 地主胜利！' : '🎉 农民胜利！' }}
          </div>
          
          <div class="game-over-info">
            <div class="winner-info">
              <div class="winner-label">获胜玩家：</div>
              <div class="winner-name">玩家 {{ gameStore.gameOver.winner_uid }}</div>
            </div>
            
            <div class="game-over-details">
              <div class="detail-row">
                <span>叫分：</span>
                <span>{{ gameStore.gameOver.landlord_score }} 分</span>
              </div>
              <div class="detail-row">
                <span>倍率：</span>
                <span>{{ gameStore.gameOver.multiplier }} 倍</span>
              </div>
              <div class="detail-row">
                <span>基础奖励：</span>
                <span>{{ gameStore.gameOver.base_reward }} 金币</span>
              </div>
            </div>
            
            <div class="money-changes">
              <div class="money-changes-title">金币变化：</div>
              <div class="money-change-item" v-for="(change, index) in gameStore.gameOver.money_changes" :key="index">
                <span class="player-name">玩家 {{ gameStore.gameOver.player_uids[index] }}：</span>
                <span class="money-amount" :class="{'positive': change > 0, 'negative': change < 0}">
                  {{ change > 0 ? '+' : '' }}{{ change }} 金币
                </span>
              </div>
            </div>
            
            <!-- 继续游戏投票进度 -->
            <div class="vote-progress" v-if="gameStore.gameOver && !gameStore.gameOver.all_voted">
              <div class="vote-progress-title">继续游戏投票：</div>
              <div class="vote-progress-bar">
                <div class="vote-progress-fill" :style="{width: (gameStore.gameOver.vote_count || 0) / (gameStore.gameOver.total_players || 3) * 100 + '%'}"></div>
              </div>
              <div class="vote-progress-text">
                {{ gameStore.gameOver.vote_count || 0 }} / {{ gameStore.gameOver.total_players || 3 }} 名玩家已投票
              </div>
            </div>
          </div>
          
          <div class="game-over-actions">
            <button class="continue-btn" @click="handleContinueGame" :disabled="gameStore.gameOver && gameStore.gameOver.vote_count && gameStore.gameOver.vote_count >= (gameStore.gameOver.total_players || 3)">继续游戏</button>
            <button class="exit-btn" @click="handleExitGame">退出游戏</button>
          </div>
        </div>
      </div>

      <!-- 中间区域：显示上次出的牌 -->
      <div class="last-played-cards-panel" v-if="gameStore.lastPlayedCards.length > 0 && !gameStore.callLandlordPhase.active">
        <div class="last-played-label">{{ getLastPlayedPlayerName() }} 出的牌：</div>
        <div class="last-played-cards-list">
          <img
            v-for="(card, idx) in gameStore.lastPlayedCards"
            :key="idx"
            class="last-played-card-img"
            :src="getCardImage(card)"
            :alt="`牌${idx + 1}`"
          />
        </div>
      </div>

    </div>

      <!-- 左下角：当前玩家信息 -->
    <div class="player-panel player-self" v-if="getPlayerInfo(0)">
      <div class="player-avatar">
        <img v-if="userStore.userInfo" :src="getPlayerAvatar(userStore.userInfo.uid)" :alt="userStore.userName" class="avatar-img" />
      </div>
      <div class="player-info">
        <div class="player-badge" :class="{'badge-landlord': userStore.userInfo && isLandlord(userStore.userInfo.uid), 'badge-peasant': userStore.userInfo && !isLandlord(userStore.userInfo.uid) && gameStore.landlordUid}" v-if="userStore.userInfo && getPlayerRole(userStore.userInfo.uid)">{{ getPlayerRole(userStore.userInfo.uid) }}</div>
        <div class="player-name">{{ userStore.userName }}</div>
        <div class="player-level">17</div>
        <div class="player-money">💰 {{ userStore.userMoney }}</div>
        <div class="player-cards-count" v-if="gameStore.handCards.length > 0">
          剩余手牌: {{ gameStore.handCards.length }} 张
        </div>
      </div>
      <!-- 聊天气泡 -->
      <div class="chat-bubble" v-if="userStore.userInfo && getPlayerChatBubble(userStore.userInfo.uid) && getPlayerChatBubble(userStore.userInfo.uid).visible" :class="{'bubble-enter': getPlayerChatBubble(userStore.userInfo.uid)?.visible}">
        <div class="chat-bubble-content">{{ getPlayerChatBubble(userStore.userInfo.uid)?.message }}</div>
      </div>
    </div>

    <!-- 右键菜单 -->
    <div class="context-menu-overlay" v-if="showContextMenu" @click="closeContextMenu">
      <div class="context-menu" :style="{ left: contextMenuPosition.x + 'px', top: contextMenuPosition.y + 'px' }" @click.stop>
        <div class="context-menu-item" @click="handleSendFriendRequest">
          <span>添加好友</span>
        </div>
      </div>
    </div>

    <!-- 右下角：聊天按钮 -->
    <!-- 聊天按钮和输入框容器 -->
    <div class="chat-container">
      <button class="chat-fixed-btn" @click="handleChat">💬</button>
      <!-- 聊天输入框 - 定位在按钮上方 -->
      <div class="chat-input-panel" v-if="showChatInput">
        <div class="chat-input-header">
          <span>发送消息</span>
          <button class="chat-close-btn" @click="showChatInput = false">×</button>
        </div>
        <div class="chat-input-body">
          <input 
            type="text" 
            v-model="chatMessage" 
            @keyup.enter="sendChatMessage"
            @keyup.esc="showChatInput = false"
            placeholder="输入消息..."
            class="chat-input-field"
            ref="chatInputRef"
            maxlength="100"
          />
        </div>
        <div class="chat-input-footer">
          <button class="chat-send-btn" @click="sendChatMessage" :disabled="!chatMessage.trim()">发送</button>
          <button class="chat-cancel-btn" @click="showChatInput = false">取消</button>
        </div>
      </div>
    </div>

    <!-- 叫地主阶段：倒计时和叫分按钮 -->
    <div class="call-landlord-panel" v-if="gameStore.callLandlordPhase.active">
      <div class="timer-display">
        <div class="timer-circle">
          <div class="timer-text">{{ gameStore.callLandlordPhase.remainingSeconds }}</div>
          <div class="timer-label">秒</div>
        </div>
      </div>
      
      <div class="call-landlord-info">
        <div class="current-round">第 {{ gameStore.callLandlordPhase.currentRound }} 轮叫分（{{ gameStore.callLandlordPhase.currentScore }}分）</div>
        <div class="player-scores">
          <span v-for="(score, index) in gameStore.callLandlordPhase.playerScores" :key="index" 
                class="score-item" :class="{ 'current-player': index === gameStore.callLandlordPhase.currentPlayerIndex }">
            玩家{{ index + 1 }}: {{ score }}分
          </span>
        </div>
      </div>
      
      <div class="call-landlord-actions" v-if="isMyTurn()">
        <!-- 判断逻辑：如果还没有人叫过地主（所有玩家分数都是0），显示"叫地主"；否则显示"抢地主" -->
        <template v-if="!gameStore.callLandlordPhase.playerScores || gameStore.callLandlordPhase.playerScores.every(score => score === 0)">
          <button class="action-btn call-btn" @click="handleCallLandlord">
            叫地主 ({{ gameStore.callLandlordPhase.currentScore }}分)
          </button>
          <button class="action-btn no-call-btn" @click="handleNoCall">
            不叫
          </button>
        </template>
        <template v-else>
          <button class="action-btn rob-btn" @click="handleCallLandlord">
            抢地主 ({{ gameStore.callLandlordPhase.currentScore }}分)
          </button>
          <button class="action-btn no-call-btn" @click="handleNoCall">
            不叫
          </button>
        </template>
      </div>
      <div class="waiting-turn" v-else>
        <div class="waiting-text">等待玩家 {{ getCurrentPlayerName() }} 操作...</div>
      </div>
    </div>

    <!-- 操作按钮区域（不要、出牌）- 放在牌上方（出牌阶段且是我的回合时显示） -->
    <div class="game-actions" v-if="gameStore.handCards.length > 0 && !gameStore.callLandlordPhase.active && isMyTurn()">
      <!-- 只有在不是必须出牌的情况下才显示"不要"按钮 -->
      <button 
        v-if="!gameStore.mustPlay" 
        class="action-btn pass-btn" 
        @click="handlePass"
      >
        不要
      </button>
      <button class="action-btn play-btn" @click="handlePlayCards" :disabled="gameStore.selectedCards.length === 0">
        出牌 ({{ gameStore.selectedCardsCount }})
      </button>
      <!-- 如果必须出牌，显示提示信息 -->
      <div v-if="gameStore.mustPlay" class="must-play-hint">
        必须出牌，不能跳过
      </div>
    </div>

    <!-- 底部手牌区域 -->
    <div class="hand-cards-area" v-if="gameStore.handCards.length > 0">
      <!-- 排序按钮 -->
      <button class="sort-cards-btn" @click="handleSortCards" title="排序手牌">
        <span class="sort-btn-text">排<br>序</span>
      </button>
      
      <div class="hand-cards-list">
        <div 
          v-for="(card, index) in gameStore.handCards" 
          :key="index"
          class="hand-card"
          :class="{ 'selected': gameStore.selectedCards.includes(index) }"
          @click="toggleCard(index)"
        >
          <img 
            :src="getCardImage(card)" 
            :alt="`${getCardInfo(card).rank}${getCardInfo(card).suit !== 'joker' ? getCardInfo(card).suit : ''}`"
            class="card-image"
          />
        </div>
      </div>
    </div>

    <!-- 等待手牌 -->
    <div v-if="!handReceived" class="waiting-overlay">
      <div class="waiting-content">
        <p>等待接收手牌...</p>
        <p v-if="!gameStore.connected" class="warning">WebSocket 未连接，请检查网络连接</p>
      </div>
    </div>
  </div>
</template>

<style scoped>
.game-container {
  position: fixed;
  top: 0; /* 从顶部开始，不预留导航栏空间 */
  left: 0;
  right: 0;
  bottom: 0;
  min-height: 100vh;
  background-image: url('../assets/bgImg/gameBgImg.png');
  background-size: cover;
  background-position: center;
  background-repeat: no-repeat;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}

/* 顶部信息栏容器（包含底牌和计时器） */
.top-info-bar {
  position: fixed;
  top: 20px;
  left: 50%;
  transform: translateX(-50%);
  display: flex;
  align-items: center;
  gap: 20px;
  z-index: 260;
}

/* 顶部倒计时显示区域 */
.top-timer-bar {
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 16px;
  background: rgba(255, 255, 255, 0.9);
  border: 1px solid rgba(255, 255, 255, 0.5);
  border-radius: 16px;
  padding: 16px 20px;
  box-shadow: 0 4px 14px rgba(0, 0, 0, 0.15);
  backdrop-filter: blur(6px);
  min-height: 112px; /* 与底牌区域高度一致：标题(18+12) + 卡片(80) + padding(16*2) = 142px，但内容区域约112px */
  box-sizing: border-box;
}

.timer-info {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 4px;
  flex-shrink: 0;
}

.timer-text-large {
  font-size: 36px;
  font-weight: bold;
  color: #ff5722;
  text-shadow: 0 0 10px rgba(255, 87, 34, 0.3);
  line-height: 1;
}

.timer-label-small {
  font-size: 16px;
  color: #666;
}

.current-player-info {
  display: flex;
  flex-direction: column;
  align-items: flex-start;
  justify-content: center;
  gap: 8px;
  color: #333;
  font-size: 16px;
  flex: 1;
}

.current-player-row {
  display: flex;
  align-items: center;
  gap: 8px;
}

.current-player-label {
  font-size: 16px;
  color: #666;
}

.current-player-name {
  font-size: 16px;
  font-weight: bold;
  color: #4caf50;
  padding: 6px 14px;
  background: rgba(76, 175, 80, 0.15);
  border-radius: 8px;
  border: 1px solid rgba(76, 175, 80, 0.3);
}

.round-info {
  font-size: 14px;
  color: #666;
  padding: 4px 12px;
  background: rgba(0, 0, 0, 0.05);
  border-radius: 8px;
}

/* 游戏主区域 */
.game-main-area {
  position: relative;
  flex: 1;
  display: flex;
  align-items: center;
  justify-content: center;
  padding: 20px;
  padding-top: 20px;
  overflow: hidden;
}

/* 正上方底牌展示 */
.bottom-cards-panel {
  position: relative;
  background: rgba(255, 255, 255, 0.9);
  border: 1px solid rgba(255, 255, 255, 0.5);
  border-radius: 16px;
  padding: 16px 20px;
  box-shadow: 0 4px 14px rgba(0, 0, 0, 0.15);
  backdrop-filter: blur(6px);
  min-height: 112px;
  box-sizing: border-box;
  display: flex;
  flex-direction: column;
  justify-content: center;
}

.bottom-cards-title {
  color: #333;
  font-size: 18px;
  font-weight: bold;
  margin-bottom: 12px;
  text-align: center;
}

.bottom-cards-list {
  display: flex;
  gap: 10px;
}

.bottom-card-img {
  width: 56px;
  height: 80px;
  border-radius: 8px;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.35);
  background: #fff;
  object-fit: cover;
}

/* 上次出的牌面板 */
.last-played-cards-panel {
  position: absolute;
  top: 50%;
  left: 50%;
  transform: translate(-50%, -50%);
  background: rgba(255, 255, 255, 0.95);
  padding: 20px 30px;
  border-radius: 16px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.4);
  z-index: 50;
  min-width: 300px;
  text-align: center;
}

.last-played-label {
  font-size: 18px;
  font-weight: bold;
  color: #333;
  margin-bottom: 12px;
}

.last-played-cards-list {
  display: flex;
  gap: 8px;
  justify-content: center;
  flex-wrap: wrap;
}

.last-played-card-img {
  width: 50px;
  height: 70px;
  border-radius: 8px;
  box-shadow: 0 2px 10px rgba(0, 0, 0, 0.3);
  background: #fff;
  object-fit: cover;
}

/* 玩家面板 */
.player-panel {
  position: relative; /* 让聊天气泡可以相对于它定位 */
  display: flex;
  align-items: center;
  gap: 20px; /* 增加间距 */
  background: rgba(255, 255, 255, 0.95);
  padding: 20px 25px; /* 增加内边距 */
  border-radius: 18px; /* 稍微增加圆角 */
  box-shadow: 0 4px 15px rgba(0, 0, 0, 0.3);
  min-width: 280px; /* 增加最小宽度 */
}

.player-left {
  position: absolute; /* 左上玩家需要绝对定位 */
  top: 200px;
  left: 20px;
}

.player-right {
  position: absolute; /* 右上玩家需要绝对定位 */
  top: 200px; /* 调整位置，为离开按钮留出空间 */
  right: 20px;
}

.player-self {
  position: fixed; /* 当前玩家固定在底部 */
  bottom: 80px;
  left: 120px;
  z-index: 80;
}

.player-avatar {
  width: 80px; /* 增加头像大小 */
  height: 80px;
  border-radius: 50%;
  overflow: hidden;
  background: #f0f0f0;
  display: flex;
  align-items: center;
  justify-content: center;
  flex-shrink: 0;
  border-radius: 50%;
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  display: flex;
  align-items: center;
  justify-content: center;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
  flex-shrink: 0; /* 防止头像被压缩 */
}

.avatar-placeholder {
  font-size: 40px; /* 增加头像图标大小 */
}

.avatar-img {
  width: 100%;
  height: 100%;
  object-fit: cover;
  border-radius: 50%;
}

.player-info {
  flex: 1;
}

.player-badge {
  display: inline-block;
  color: white;
  padding: 6px 14px; /* 增加内边距 */
  border-radius: 14px;
  font-size: 14px; /* 增加字体大小 */
  font-weight: bold;
  margin-bottom: 8px;
}

/* 地主身份标识样式 */
.badge-landlord {
  background: #ff6b35;
}

/* 农民身份标识样式 */
.badge-peasant {
  background: #4caf50;
}

.player-name {
  font-size: 20px; /* 增加名字字体大小 */
  font-weight: bold;
  color: #333;
  margin-bottom: 8px;
}

.player-level {
  display: inline-block;
  background: white;
  border: 2px solid #2196f3;
  color: #2196f3;
  padding: 4px 12px; /* 增加内边距 */
  margin-top: 4px;
  border-radius: 10px;
  font-size: 14px; /* 增加字体大小 */
  font-weight: bold;
  margin-right: 12px;
}

.player-money {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  color: #ff9800;
  font-size: 16px; /* 增加字体大小 */
  font-weight: bold;
  margin-top: 4px;
}

.player-cards-count {
  color: #f44336;
  font-size: 16px;
  font-weight: bold;
  margin-top: 8px;
}


/* 手牌区域 */
.hand-cards-area {
  position: fixed;
  bottom: 100px; /* 调整位置，为按钮留出空间 */
  left: 0;
  right: 0;
  padding: 10px 20px;
  display: flex;
  align-items: center;
  justify-content: center;
  gap: 15px;
  z-index: 50;
  overflow: visible; /* 允许选中的牌向上移动时不被截断 */
}

/* 排序按钮 */
.sort-cards-btn {
  padding: 10px 15px;
  background: #2196f3;
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: bold;
  cursor: pointer;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.3);
  transition: all 0.3s;
  flex-shrink: 0;
  display: flex;
  align-items: center;
  justify-content: center;
  line-height: 1.2;
}

.sort-btn-text {
  display: inline-block;
  text-align: center;
  letter-spacing: 0;
}

.sort-cards-btn:hover {
  background: #1976d2;
  transform: scale(1.05);
}

.sort-cards-btn:active {
  transform: scale(0.95);
}

.hand-cards-list {
  display: flex;
  gap: 5px;
  justify-content: center;
  flex-wrap: nowrap;
  overflow-x: auto;
  overflow-y: visible; /* 允许垂直方向的溢出，避免截断选中的牌 */
  padding: 10px 0;
  padding-top: 30px; /* 增加顶部内边距，为选中的牌留出空间 */
  max-width: calc(100% - 100px); /* 为排序按钮留出空间 */
}

.hand-card {
  width: 70px;
  height: 98px;
  border-radius: 6px;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.3);
  transition: transform 0.2s, box-shadow 0.2s;
  cursor: pointer;
  overflow: hidden;
  background: white;
  flex-shrink: 0;
}

.hand-card:hover {
  transform: translateY(-15px);
  box-shadow: 0 6px 16px rgba(0, 0, 0, 0.4);
  z-index: 10;
}

.hand-card.selected {
  transform: translateY(-20px);
  box-shadow: 0 8px 20px rgba(255, 193, 7, 0.6);
  border: 3px solid #ffc107;
  z-index: 15;
}

.card-image {
  width: 100%;
  height: 100%;
  object-fit: cover;
  display: block;
}

/* 离开游戏按钮（右上角） */
.leave-game-btn {
  position: fixed;
  top: 20px; /* 固定在顶部右上角 */
  right: 20px;
  padding: 10px 20px;
  background: #f44336;
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: bold;
  cursor: pointer;
  z-index: 100; /* 确保在玩家面板之上 */
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.3);
  transition: background 0.3s;
}

.leave-game-btn:hover {
  background: #d32f2f;
}

/* 聊天气泡 */
.chat-bubble {
  position: absolute;
  top: -60px;
  left: 50%;
  transform: translateX(-50%);
  background: rgba(0, 0, 0, 0.85);
  color: white;
  padding: 8px 12px;
  border-radius: 12px;
  font-size: 14px;
  max-width: 200px;
  word-wrap: break-word;
  white-space: normal;
  box-shadow: 0 2px 10px rgba(0, 0, 0, 0.3);
  z-index: 100;
  opacity: 0;
  pointer-events: none;
  transition: opacity 0.3s ease, transform 0.3s ease;
}

.chat-bubble.bubble-enter {
  opacity: 1;
  transform: translateX(-50%) translateY(-5px);
  pointer-events: auto;
}

.chat-bubble-content {
  line-height: 1.4;
}

/* 聊天气泡箭头 */
.chat-bubble::after {
  content: '';
  position: absolute;
  bottom: -8px;
  left: 50%;
  transform: translateX(-50%);
  width: 0;
  height: 0;
  border-left: 8px solid transparent;
  border-right: 8px solid transparent;
  border-top: 8px solid rgba(0, 0, 0, 0.85);
}

/* 聊天容器 - 包含按钮和输入框 */
.chat-container {
  position: fixed;
  bottom: 120px;
  right: 300px;
  z-index: 200;
}

/* 聊天输入面板 - 定位在按钮上方 */
.chat-input-panel {
  position: absolute;
  bottom: 80px; /* 按钮高度60px + 10px间距 */
  right: -200px;
  background: white;
  border-radius: 12px;
  padding: 20px;
  min-width: 350px;
  max-width: 400px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.3);
  animation: slideDown 0.3s ease;
}

@keyframes slideDown {
  from {
    transform: translateY(-10px);
    opacity: 0;
  }
  to {
    transform: translateY(0);
    opacity: 1;
  }
}

.chat-input-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  margin-bottom: 15px;
  font-size: 18px;
  font-weight: bold;
  color: #333;
}

.chat-close-btn {
  background: none;
  border: none;
  font-size: 24px;
  color: #666;
  cursor: pointer;
  padding: 0;
  width: 30px;
  height: 30px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 50%;
  transition: background 0.2s;
}

.chat-close-btn:hover {
  background: #f0f0f0;
}

.chat-input-body {
  margin-bottom: 15px;
}

.chat-input-field {
  width: 100%;
  padding: 12px;
  border: 2px solid #e0e0e0;
  border-radius: 8px;
  font-size: 16px;
  outline: none;
  transition: border-color 0.2s;
  box-sizing: border-box;
}

.chat-input-field:focus {
  border-color: #2196f3;
}

.chat-input-footer {
  display: flex;
  gap: 10px;
  justify-content: flex-end;
}

.chat-send-btn, .chat-cancel-btn {
  padding: 10px 20px;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: bold;
  cursor: pointer;
  transition: all 0.2s;
}

.chat-send-btn {
  background: #2196f3;
  color: white;
}

.chat-send-btn:hover:not(:disabled) {
  background: #1976d2;
}

.chat-send-btn:disabled {
  background: #ccc;
  cursor: not-allowed;
}

.chat-cancel-btn {
  background: #e0e0e0;
  color: #333;
}

.chat-cancel-btn:hover {
  background: #d0d0d0;
}

/* 聊天按钮（右下角） */
.chat-fixed-btn {
  position: relative;
  width: 60px;
  height: 60px;
  border-radius: 50%;
  background: #4caf50;
  color: white;
  border: none;
  font-size: 24px;
  cursor: pointer;
  z-index: 100;
  box-shadow: 0 4px 12px rgba(0, 0, 0, 0.3);
  transition: all 0.3s;
}

.chat-fixed-btn:hover {
  background: #388e3c;
  transform: scale(1.1);
}

/* 操作按钮区域（提示、不要、出牌）- 放在牌上方 */
.game-actions {
  position: fixed;
  bottom: 240px; /* 放在手牌上方，确保不遮挡手牌（手牌在 bottom: 100px，高度约 98px） */
  left: 50%;
  transform: translateX(-50%);
  display: flex;
  gap: 15px;
  align-items: center;
  z-index: 90;
  background: transparent; /* 确保没有背景 */
}

.action-btn {
  padding: 12px 24px;
  border: none;
  border-radius: 25px;
  font-size: 16px;
  font-weight: bold;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
}

.pass-btn {
  background: #9e9e9e;
  color: white;
}

.pass-btn:hover {
  background: #757575;
  transform: scale(1.05);
}

.must-play-hint {
  color: #ff6b6b;
  font-size: 14px;
  font-weight: bold;
  padding: 8px 16px;
  background: rgba(255, 107, 107, 0.1);
  border-radius: 8px;
  border: 1px solid rgba(255, 107, 107, 0.3);
  margin-top: 8px;
  text-align: center;
}

.play-btn {
  background: #f44336;
  color: white;
  padding: 12px 30px;
}

.play-btn:hover:not(:disabled) {
  background: #d32f2f;
  transform: scale(1.05);
}

.play-btn:disabled {
  opacity: 0.5;
  cursor: not-allowed;
}

/* 等待覆盖层 */
.waiting-overlay {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  background: rgba(0, 0, 0, 0.5);
  display: flex;
  align-items: center;
  justify-content: center;
  z-index: 200;
}

.waiting-content {
  background: white;
  padding: 40px 60px;
  border-radius: 15px;
  text-align: center;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.3);
}

.waiting-content p {
  margin: 10px 0;
  font-size: 18px;
  color: #333;
}

.waiting-content .warning {
  color: #f44336;
  font-weight: bold;
}

/* 叫地主面板 */
.call-landlord-panel {
  position: fixed;
  top: 50%;
  left: 50%;
  transform: translate(-50%, -50%);
  background: rgba(255, 255, 255, 0.95);
  border-radius: 20px;
  padding: 30px 40px;
  box-shadow: 0 8px 32px rgba(0, 0, 0, 0.3);
  z-index: 200;
  min-width: 400px;
  text-align: center;
}

.timer-display {
  margin-bottom: 20px;
}

.timer-circle {
  width: 120px;
  height: 120px;
  border-radius: 50%;
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  margin: 0 auto;
  box-shadow: 0 4px 15px rgba(0, 0, 0, 0.3);
}

.timer-text {
  font-size: 48px;
  font-weight: bold;
  color: white;
  line-height: 1;
}

.timer-label {
  font-size: 16px;
  color: white;
  margin-top: 5px;
}

.call-landlord-info {
  margin-bottom: 20px;
}

.current-round {
  font-size: 18px;
  font-weight: bold;
  color: #333;
  margin-bottom: 10px;
}

.player-scores {
  display: flex;
  justify-content: center;
  gap: 15px;
  flex-wrap: wrap;
}

.score-item {
  padding: 8px 15px;
  background: #f5f5f5;
  border-radius: 10px;
  font-size: 14px;
  color: #666;
}

.score-item.current-player {
  background: #2196f3;
  color: white;
  font-weight: bold;
}

.call-landlord-actions {
  display: flex;
  gap: 15px;
  justify-content: center;
}

.call-btn {
  background: #4caf50;
  color: white;
  padding: 15px 30px;
  font-size: 16px;
  font-weight: bold;
  border: none;
  border-radius: 25px;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
}

.call-btn:hover {
  background: #45a049;
  transform: scale(1.05);
}

.no-call-btn {
  background: #f44336;
  color: white;
}

/* 游戏结束对话框样式 */
.game-over-overlay {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  background: rgba(0, 0, 0, 0.7);
  display: flex;
  justify-content: center;
  align-items: center;
  z-index: 9999;
}

.game-over-dialog {
  background: white;
  border-radius: 20px;
  padding: 30px;
  max-width: 500px;
  width: 90%;
  box-shadow: 0 10px 40px rgba(0, 0, 0, 0.3);
  animation: slideDown 0.3s ease-out;
}

@keyframes slideDown {
  from {
    transform: translateY(-50px);
    opacity: 0;
  }
  to {
    transform: translateY(0);
    opacity: 1;
  }
}

.game-over-title {
  font-size: 32px;
  font-weight: bold;
  text-align: center;
  margin-bottom: 20px;
  padding: 15px;
  border-radius: 10px;
}

.game-over-title.landlord-won {
  background: linear-gradient(135deg, #ff6b6b, #ee5a6f);
  color: white;
}

.game-over-title.farmer-won {
  background: linear-gradient(135deg, #4ecdc4, #44a08d);
  color: white;
}

.game-over-info {
  margin-bottom: 25px;
}

.winner-info {
  display: flex;
  justify-content: space-between;
  align-items: center;
  padding: 15px;
  background: #f5f5f5;
  border-radius: 8px;
  margin-bottom: 15px;
}

.winner-label {
  font-weight: bold;
  color: #666;
}

.winner-name {
  font-size: 18px;
  font-weight: bold;
  color: #333;
}

.game-over-details {
  background: #f9f9f9;
  padding: 15px;
  border-radius: 8px;
  margin-bottom: 15px;
}

.detail-row {
  display: flex;
  justify-content: space-between;
  padding: 8px 0;
  border-bottom: 1px solid #eee;
}

.detail-row:last-child {
  border-bottom: none;
}

.detail-row span:first-child {
  color: #666;
}

.detail-row span:last-child {
  font-weight: bold;
  color: #333;
}

.money-changes {
  background: #fff9e6;
  padding: 15px;
  border-radius: 8px;
  border: 2px solid #ffd700;
}

.money-changes-title {
  font-weight: bold;
  margin-bottom: 10px;
  color: #333;
}

.money-change-item {
  display: flex;
  justify-content: space-between;
  padding: 8px 0;
  border-bottom: 1px solid #ffe082;
}

.money-change-item:last-child {
  border-bottom: none;
}

.player-name {
  color: #666;
}

.money-amount {
  font-weight: bold;
  font-size: 16px;
}

.money-amount.positive {
  color: #4caf50;
}

.money-amount.negative {
  color: #f44336;
}

.game-over-actions {
  display: flex;
  gap: 15px;
  margin-top: 20px;
}

.continue-btn,
.exit-btn {
  flex: 1;
  padding: 15px 30px;
  font-size: 16px;
  font-weight: bold;
  border: none;
  border-radius: 25px;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
}

.continue-btn {
  background: #4caf50;
  color: white;
}

.continue-btn:hover {
  background: #45a049;
  transform: scale(1.05);
}

.exit-btn {
  background: #f44336;
  color: white;
}

.exit-btn:hover:not(:disabled) {
  background: #da190b;
  transform: scale(1.05);
}

.continue-btn:disabled,
.exit-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
  transform: none;
}

/* 投票进度样式 */
.vote-progress {
  margin-top: 20px;
  padding: 15px;
  background: #f0f0f0;
  border-radius: 8px;
}

.vote-progress-title {
  font-weight: bold;
  margin-bottom: 10px;
  color: #333;
}

.vote-progress-bar {
  width: 100%;
  height: 24px;
  background: #e0e0e0;
  border-radius: 12px;
  overflow: hidden;
  margin-bottom: 8px;
}

.vote-progress-fill {
  height: 100%;
  background: linear-gradient(90deg, #4caf50, #45a049);
  transition: width 0.3s ease;
  border-radius: 12px;
}

.vote-progress-text {
  text-align: center;
  font-size: 14px;
  color: #666;
}

/* 右键菜单样式 */
.context-menu-overlay {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  z-index: 1000;
  background: transparent;
}

.context-menu {
  position: fixed;
  background: white;
  border-radius: 8px;
  box-shadow: 0 4px 12px rgba(0, 0, 0, 0.15);
  min-width: 150px;
  padding: 4px 0;
  z-index: 1001;
  transform: translate(-50%, -100%);
  margin-top: -8px;
}

.context-menu-item {
  padding: 10px 16px;
  cursor: pointer;
  font-size: 14px;
  color: #333;
  transition: background-color 0.2s;
  user-select: none;
}

.context-menu-item:hover {
  background-color: #f0f0f0;
}

.context-menu-item:active {
  background-color: #e0e0e0;
}

.no-call-btn:hover {
  background: #da190b;
  transform: scale(1.05);
}

.waiting-turn {
  padding: 20px;
  color: #666;
  font-size: 16px;
}

.waiting-text {
  font-weight: bold;
}

.rob-btn {
  background: #ff9800;
  color: white;
  padding: 15px 30px;
  font-size: 16px;
  font-weight: bold;
  border: none;
  border-radius: 25px;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
}

.rob-btn:hover {
  background: #f57c00;
  transform: scale(1.05);
}
</style>

