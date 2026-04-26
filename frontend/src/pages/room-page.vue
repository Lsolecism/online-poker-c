<script setup>
import { ref, onMounted, onBeforeUnmount, computed, nextTick } from 'vue'
import { getRoomInfo, leaveRoom, setPlayerReady, getProfile, joinRoom, inviteFriendToRoom, getFriendList, sendRoomMessage, getRoomMessages, startGame } from '../utils/api.js'
import backImg from '../assets/bgImg/back.jpg'

const props = defineProps({
  roomId: {
    type: Number,
    required: true
  }
})

const emit = defineEmits(['leave-room', 'token-expired', 'start-game'])

// 状态管理
const room = ref(null)
const userInfo = ref(null)
const loading = ref(false)
const error = ref(null)
const refreshTimer = ref(null)
const REFRESH_INTERVAL = 2000  // 2秒刷新一次房间信息
const leaving = ref(false)
const settingReady = ref(false)
const showInviteDialog = ref(false)
const friends = ref([])
const loadingFriends = ref(false)
const inviting = ref(false)
const selectedFriendId = ref(null)
const roomMessages = ref([])
const messageInput = ref('')
const sendingMessage = ref(false)
const lastMessageTimestamp = ref(0)
const messagePollTimer = ref(null)
const MESSAGE_POLL_INTERVAL = 2000  // 2秒轮询一次消息

// WebSocket 相关
const ws = ref(null)
const wsUrl = ref(null)
const handCards = ref([])  // 手牌
const startingGame = ref(false)

// 计算属性
const isOwner = computed(() => {
  return userInfo.value && room.value && userInfo.value.uid === room.value.owner_id
})

const currentPlayerIndex = computed(() => {
  if (!userInfo.value || !room.value) return -1
  return room.value.player_ids.findIndex(id => id === userInfo.value.uid)
})

const isReady = computed(() => {
  const index = currentPlayerIndex.value
  return index >= 0 && room.value && room.value.player_ready[index]
})

const canStartGame = computed(() => {
  if (!room.value) return false
  // 所有玩家都准备好了，且房间未开始
  return room.value.player_count === 3 && 
         room.value.player_ready.every(ready => ready) &&
         !room.value.is_started
})

// 加载用户信息
const loadUserInfo = async () => {
  try {
    const data = await getProfile()
    userInfo.value = data
    console.log('加载用户信息成功:', {
      uid: data.uid,
      name: data.name,
      email: data.email
    })
  } catch (err) {
    console.error('获取用户信息失败:', err)
    if (err.status === 401) {
      emit('token-expired')
    }
  }
}

// 加载房间信息
const loadRoomInfo = async (silent = false) => {
  if (!silent) {
    loading.value = true
  }
  error.value = null
  try {
    const data = await getRoomInfo(props.roomId)
    // 后端直接返回room对象，不是{ room: ... }格式
    room.value = data
    
    // 如果游戏已开始，自动跳转到游戏页面
    if (data.is_started) {
      emit('start-game', props.roomId)
    }
  } catch (err) {
    console.error('获取房间信息失败:', err)
    if (err.status === 401) {
      error.value = '登录已过期，请重新登录'
      setTimeout(() => {
        emit('token-expired')
      }, 1500)
    } else if (err.status === 404) {
      error.value = '房间不存在'
      setTimeout(() => {
        emit('leave-room')
      }, 1500)
    } else {
      if (!silent) {
        error.value = err.data?.message || err.message || '获取房间信息失败'
      }
    }
  } finally {
    if (!silent) {
      loading.value = false
    }
  }
}

// 检查并更新房间信息（增量更新，避免闪烁）
const checkAndUpdateRoom = async () => {
  try {
    const data = await getRoomInfo(props.roomId)
    const newRoom = data
    
    if (!room.value) {
      room.value = newRoom
      // 如果游戏已开始，立即跳转
      if (newRoom.is_started) {
        console.log('检测到游戏已开始，立即跳转到游戏页面')
        // 立即停止轮询，避免与游戏页面冲突
        stopAutoRefresh()
        stopMessagePolling()
        console.log('RoomPage: 已停止轮询（准备跳转到游戏页面）')
        emit('start-game', props.roomId)
      }
      return
    }
    
    // 检查是否有变化
    let hasChanges = false
    const wasStarted = room.value.is_started
    const isNowStarted = newRoom.is_started
    
    // 检查玩家数量、准备状态、游戏状态等关键字段
    if (room.value.player_count !== newRoom.player_count ||
        room.value.is_full !== newRoom.is_full ||
        room.value.is_started !== newRoom.is_started) {
      hasChanges = true
    }
    
    // 检查玩家ID数组
    if (!hasChanges && room.value.player_ids.length !== newRoom.player_ids.length) {
      hasChanges = true
    }
    
    // 检查准备状态数组（只检查已有的玩家）
    if (!hasChanges) {
      const minCount = Math.min(room.value.player_ready.length, newRoom.player_ready.length)
      for (let i = 0; i < minCount; i++) {
        if (room.value.player_ready[i] !== newRoom.player_ready[i]) {
          hasChanges = true
          break
        }
      }
      // 如果数组长度不同，也有变化
      if (room.value.player_ready.length !== newRoom.player_ready.length) {
        hasChanges = true
      }
    }
    
    // 只在有变化时才更新
    if (hasChanges) {
      room.value = newRoom
      
      // 如果游戏刚刚开始（从未开始变为已开始），跳转到游戏页面
      if (!wasStarted && isNowStarted) {
        console.log('检测到游戏开始，跳转到游戏页面')
        // 立即停止轮询，避免与游戏页面冲突
        stopAutoRefresh()
        stopMessagePolling()
        console.log('RoomPage: 已停止轮询（准备跳转到游戏页面）')
        emit('start-game', props.roomId)
      }
    }
  } catch (err) {
    console.error('检查房间信息失败:', err)
    if (err.status === 404) {
      // 房间不存在，离开房间
      emit('leave-room')
    }
  }
}

// 离开房间
const handleLeaveRoom = async () => {
  if (leaving.value) return
  
  if (!confirm('确定要离开房间吗？')) {
    return
  }
  
  leaving.value = true
  try {
    await leaveRoom(props.roomId)
    emit('leave-room')
  } catch (err) {
    console.error('离开房间失败:', err)
    alert(err.data?.message || err.message || '离开房间失败')
  } finally {
    leaving.value = false
  }
}

// 设置准备状态
const handleToggleReady = async () => {
  if (settingReady.value) return
  
  // 添加调试信息
  console.log('准备状态切换 - 当前用户信息:', {
    uid: userInfo.value?.uid,
    name: userInfo.value?.name,
    roomId: props.roomId,
    currentPlayerIndex: currentPlayerIndex.value,
    isReady: isReady.value
  })
  
  // 检查用户是否在房间中
  if (currentPlayerIndex.value < 0) {
    alert('您不在房间中，无法设置准备状态')
    return
  }
  
  settingReady.value = true
  try {
    await setPlayerReady(props.roomId, !isReady.value)
    // 更新本地状态
    if (room.value && currentPlayerIndex.value >= 0) {
      room.value.player_ready[currentPlayerIndex.value] = !isReady.value
    }
  } catch (err) {
    console.error('设置准备状态失败:', err)
    console.error('错误详情:', {
      status: err.status,
      message: err.data?.message || err.message,
      currentUid: userInfo.value?.uid,
      roomId: props.roomId
    })
    alert(err.data?.message || err.message || '设置准备状态失败')
  } finally {
    settingReady.value = false
  }
}

// 开始游戏（仅房主）
const handleStartGame = async () => {
  if (!isOwner.value || !canStartGame.value || startingGame.value) return
  
  startingGame.value = true
  try {
    const data = await startGame(props.roomId)
    console.log('开始游戏响应:', data)
    
    if (data.code === 200) {
      // 游戏开始成功，跳转到游戏页面
      // 游戏页面会自动建立 WebSocket 连接并接收手牌
      emit('start-game', props.roomId)
    } else {
      alert(data.message || '开始游戏失败')
    }
  } catch (err) {
    console.error('开始游戏失败:', err)
    alert(err.data?.message || err.message || '开始游戏失败')
  } finally {
    startingGame.value = false
  }
}

// 连接 WebSocket
const connectWebSocket = (url) => {
  // 如果已有连接，先关闭
  if (ws.value) {
    ws.value.close()
    ws.value = null
  }
  
  const token = localStorage.getItem('auth_token')
  if (!token) {
    console.error('无法连接 WebSocket: 缺少 token')
    return
  }
  
  // 构建 WebSocket URL（包含 token）
  const wsUrlWithToken = `${url}&token=${encodeURIComponent(token)}`
  
  console.log('连接 WebSocket:', wsUrlWithToken)
  
  ws.value = new WebSocket(wsUrlWithToken)
  
  ws.value.onopen = () => {
    console.log('WebSocket 连接已建立')
  }
  
  ws.value.onmessage = (event) => {
    try {
      const data = JSON.parse(event.data)
      console.log('收到 WebSocket 消息:', data)
      handleGameMessage(data)
    } catch (err) {
      console.error('解析 WebSocket 消息失败:', err, event.data)
    }
  }
  
  ws.value.onerror = (error) => {
    console.error('WebSocket 错误:', error)
  }
  
  ws.value.onclose = () => {
    console.log('WebSocket 连接已关闭')
    ws.value = null
  }
}

// 处理游戏消息
const handleGameMessage = (data) => {
  if (data.type === 'game_hand') {
    // 收到手牌
    handCards.value = data.cards || []
    console.log('收到手牌:', handCards.value)
  } else if (data.type === 'game_state') {
    // 游戏状态更新
    console.log('游戏状态更新:', data)
  } else if (data.type === 'chat') {
    // 游戏内聊天
    console.log('游戏内聊天:', data)
  } else {
    console.log('未知消息类型:', data.type)
  }
}

// 打开邀请好友对话框
const openInviteDialog = async () => {
  // 计算可邀请的人数（最多3人，减去当前人数）
  const availableSlots = 3 - (room.value?.player_count || 0)
  if (availableSlots <= 0) {
    alert('房间已满，无法邀请好友')
    return
  }

  showInviteDialog.value = true
  loadingFriends.value = true
  selectedFriendId.value = null
  
  try {
    const data = await getFriendList()
    // 只显示已接受的好友，并且排除已在房间中的好友
    const allFriends = (data.friends || []).filter(f => f.status === 1)
    const roomPlayerIds = room.value?.player_ids || []
    friends.value = allFriends.filter(f => !roomPlayerIds.includes(f.friend_id))
    
    if (friends.value.length === 0) {
      alert('没有可邀请的好友（好友已在房间中或没有好友）')
    }
  } catch (err) {
    console.error('获取好友列表失败:', err)
    alert(err.data?.message || err.message || '获取好友列表失败')
  } finally {
    loadingFriends.value = false
  }
}

// 关闭邀请好友对话框
const closeInviteDialog = () => {
  showInviteDialog.value = false
  selectedFriendId.value = null
  friends.value = []
}

// 邀请好友
const handleInviteFriend = async () => {
  if (!selectedFriendId.value) {
    alert('请选择要邀请的好友')
    return
  }

  // 再次检查房间是否还有空位
  const availableSlots = 3 - (room.value?.player_count || 0)
  if (availableSlots <= 0) {
    alert('房间已满，无法邀请好友')
    closeInviteDialog()
    return
  }

  inviting.value = true
  try {
    await inviteFriendToRoom(props.roomId, selectedFriendId.value)
    alert('邀请已发送！')
    closeInviteDialog()
    // 刷新房间信息
    await loadRoomInfo(true) // 静默刷新
  } catch (err) {
    console.error('邀请好友失败:', err)
    alert(err.data?.message || err.message || '邀请好友失败')
  } finally {
    inviting.value = false
  }
}

// 启动自动刷新
const startAutoRefresh = () => {
  if (refreshTimer.value) {
    clearInterval(refreshTimer.value)
  }
  refreshTimer.value = setInterval(async () => {
    await checkAndUpdateRoom()
  }, REFRESH_INTERVAL)
}

// 停止自动刷新
const stopAutoRefresh = () => {
  if (refreshTimer.value) {
    clearInterval(refreshTimer.value)
    refreshTimer.value = null
  }
}

// 加载房间消息
const loadRoomMessages = async (sinceTimestamp = 0) => {
  try {
    const data = await getRoomMessages(props.roomId, sinceTimestamp)
    const messages = data.messages || []
    
    if (sinceTimestamp === 0) {
      // 首次加载，替换所有消息
      roomMessages.value = messages
    } else {
      // 增量加载，只添加新消息
      const existingTimestamps = new Set(roomMessages.value.map(m => `${m.timestamp}-${m.uid}`))
      const newMessages = messages.filter(m => !existingTimestamps.has(`${m.timestamp}-${m.uid}`))
      roomMessages.value.push(...newMessages)
    }
    
    // 更新最后一条消息的时间戳
    if (messages.length > 0) {
      const latestMsg = messages[messages.length - 1]
      lastMessageTimestamp.value = latestMsg.timestamp
    }
    
    // 滚动到底部
    await nextTick()
    scrollToMessageBottom()
  } catch (err) {
    console.error('获取房间消息失败:', err)
    // 静默失败，不显示错误
  }
}

// 发送房间消息
const handleSendMessage = async () => {
  if (!messageInput.value.trim() || sendingMessage.value) return

  const messageText = messageInput.value.trim()
  sendingMessage.value = true
  
  try {
    await sendRoomMessage(props.roomId, messageText)
    messageInput.value = ''
    // 立即刷新消息列表，显示刚发送的消息
    await loadRoomMessages(0)  // 重新加载所有消息，确保显示最新消息
  } catch (err) {
    console.error('发送消息失败:', err)
    alert(err.data?.message || err.message || '发送消息失败')
  } finally {
    sendingMessage.value = false
  }
}

// 滚动消息到底部
const scrollToMessageBottom = () => {
  const messageContainer = document.querySelector('.room-messages-list')
  if (messageContainer) {
    messageContainer.scrollTop = messageContainer.scrollHeight
  }
}

// 启动消息轮询
const startMessagePolling = () => {
  if (messagePollTimer.value) {
    clearInterval(messagePollTimer.value)
  }
  messagePollTimer.value = setInterval(async () => {
    await loadRoomMessages(lastMessageTimestamp.value)
  }, MESSAGE_POLL_INTERVAL)
}

// 停止消息轮询
const stopMessagePolling = () => {
  if (messagePollTimer.value) {
    clearInterval(messagePollTimer.value)
    messagePollTimer.value = null
  }
}

// 格式化时间
const formatTime = (timestamp) => {
  if (!timestamp) return ''
  const date = new Date(timestamp * 1000)
  return date.toLocaleString('zh-CN')
}

onMounted(async () => {
  await loadUserInfo()
  
  // 先尝试加入房间（如果用户已在房间中，后端会返回200和房间信息，不会抛出错误）
  try {
    console.log('尝试加入房间:', {
      roomId: props.roomId,
      currentUid: userInfo.value?.uid
    })
    const joinResult = await joinRoom(props.roomId)
    // 如果返回了房间信息，直接使用
    if (joinResult && joinResult.room_id) {
      room.value = joinResult
      console.log('加入房间成功，房间信息:', {
        roomId: joinResult.room_id,
        playerIds: joinResult.player_ids,
        playerCount: joinResult.player_count,
        currentUid: userInfo.value?.uid,
        isInRoom: joinResult.player_ids.includes(userInfo.value?.uid)
      })
    } else {
      // 否则重新加载房间信息
      await loadRoomInfo()
    }
  } catch (err) {
    console.error('加入房间失败:', err)
    if (err.status === 401) {
      error.value = '登录已过期，请重新登录'
      setTimeout(() => {
        emit('token-expired')
      }, 1500)
      return
    } else if (err.status === 404) {
      error.value = '房间不存在'
      setTimeout(() => {
        emit('leave-room')
      }, 1500)
      return
    } else if (err.status === 403) {
      error.value = err.data?.message || '无法加入房间（私人房间需要通过邀请加入）'
      setTimeout(() => {
        emit('leave-room')
      }, 1500)
      return
    } else {
      // 其他错误（如房间已满、已开始等），仍然尝试加载房间信息（可能是房主查看房间）
      error.value = err.data?.message || err.message || '加入房间失败'
      await loadRoomInfo()
    }
  }
  
  // 加载房间消息
  await loadRoomMessages(0)
  
  startAutoRefresh()
  startMessagePolling()
  console.log('RoomPage: 已启动房间信息轮询和消息轮询')
})

onBeforeUnmount(() => {
  stopAutoRefresh()
  stopMessagePolling()
  console.log('RoomPage: 已停止房间信息轮询和消息轮询')
  
  // 关闭 WebSocket 连接
  if (ws.value) {
    ws.value.close()
    ws.value = null
  }
})
</script>

<template>
  <div class="room-container" :style="{ backgroundImage: `url(${backImg})` }">
    <div class="room-header">
      <button @click="handleLeaveRoom" class="back-btn" :disabled="leaving">
        {{ leaving ? '离开中...' : '← 离开房间' }}
      </button>
      <h1 v-if="room">{{ room.name }}</h1>
    </div>

    <div class="room-content">
      <!-- 错误提示 -->
      <div v-if="error" class="error-card">
        <p class="error-text">{{ error }}</p>
        <button @click="error = null" class="close-btn">×</button>
      </div>

      <!-- 加载中 -->
      <div v-if="loading && !room" class="loading-card">
        <p>加载中...</p>
      </div>

      <!-- 房间信息 -->
      <div v-else-if="room" class="room-info-section">
        <div class="room-details">
          <h2>房间信息</h2>
          <div class="info-grid">
            <div class="info-item">
              <span class="info-label">房间ID:</span>
              <span class="info-value">{{ room.room_id }}</span>
            </div>
            <div class="info-item">
              <span class="info-label">房间类型:</span>
              <span :class="['room-type', room.is_private ? 'private' : 'public']">
                {{ room.is_private ? '私人' : '公开' }}
              </span>
            </div>
            <div class="info-item">
              <span class="info-label">玩家数:</span>
              <span class="info-value">{{ room.player_count }}/3</span>
            </div>
            <div class="info-item">
              <span class="info-label">状态:</span>
              <span class="info-value">
                {{ room.is_started ? '游戏中' : room.is_full ? '已满员' : '等待中' }}
              </span>
            </div>
            <div class="info-item">
              <span class="info-label">创建时间:</span>
              <span class="info-value">{{ formatTime(room.created_at) }}</span>
            </div>
          </div>
        </div>

        <!-- 玩家列表 -->
        <div class="players-section">
          <h2>玩家列表</h2>
          <div class="players-grid">
            <div 
              v-for="(playerId, index) in room.player_ids" 
              :key="playerId"
              class="player-card"
              :class="{ 
                'owner': playerId === room.owner_id,
                'current': userInfo && playerId === userInfo.uid,
                'ready': room.player_ready[index]
              }"
            >
              <div class="player-header">
                <span class="player-name">玩家 {{ index + 1 }}</span>
                <span v-if="playerId === room.owner_id" class="owner-badge">房主</span>
                <span v-if="userInfo && playerId === userInfo.uid" class="current-badge">我</span>
              </div>
              <div class="player-info">
                <p>ID: {{ playerId }}</p>
                <p :class="['ready-status', room.player_ready[index] ? 'ready' : 'not-ready']">
                  {{ room.player_ready[index] ? '✓ 已准备' : '○ 未准备' }}
                </p>
              </div>
            </div>
            
            <!-- 空位 -->
            <div 
              v-for="i in (3 - room.player_ids.length)" 
              :key="`empty-${i}`"
              class="player-card empty"
            >
              <div class="player-header">
                <span class="player-name">空位 {{ room.player_ids.length + i }}</span>
              </div>
              <div class="player-info">
                <p class="empty-text">等待玩家加入...</p>
              </div>
            </div>
          </div>
        </div>

        <!-- 房间聊天 -->
        <div class="room-chat-section">
          <h2>房间聊天</h2>
          <div class="room-messages-list">
            <div v-if="roomMessages.length === 0" class="empty-messages">
              <p>暂无消息</p>
            </div>
            <div v-else class="messages-list">
              <div
                v-for="(msg, index) in roomMessages"
                :key="`${msg.timestamp}-${index}-${msg.uid}`"
                :class="['message-item', msg.uid === userInfo?.uid ? 'sent' : 'received']"
              >
                <div class="message-content">
                  <div class="message-header">
                    <span class="message-user">{{ msg.user_name || `用户${msg.uid}` }}</span>
                    <span class="message-time">{{ formatTime(msg.timestamp) }}</span>
                  </div>
                  <p class="message-text">{{ msg.message }}</p>
                </div>
              </div>
            </div>
          </div>
          <div class="room-message-input">
            <input
              v-model="messageInput"
              type="text"
              class="message-input"
              placeholder="输入消息..."
              @keyup.enter="handleSendMessage"
              :disabled="sendingMessage"
            />
            <button @click="handleSendMessage" class="send-btn" :disabled="sendingMessage || !messageInput.trim()">
              {{ sendingMessage ? '发送中...' : '发送' }}
            </button>
          </div>
        </div>

        <!-- 操作按钮 -->
        <div class="actions-section">
          <button 
            v-if="currentPlayerIndex >= 0 && !room.is_started"
            @click="handleToggleReady"
            class="ready-btn"
            :class="{ 'ready': isReady }"
            :disabled="settingReady"
          >
            {{ settingReady ? '设置中...' : (isReady ? '取消准备' : '准备') }}
          </button>
          
          <button 
            v-if="currentPlayerIndex >= 0 && !room.is_full && !room.is_started"
            @click="openInviteDialog"
            class="invite-btn"
          >
            邀请好友
            <span v-if="room" class="invite-count">({{ 3 - room.player_count }})</span>
          </button>
          
          <button 
            v-if="isOwner && canStartGame"
            @click="handleStartGame"
            class="start-btn"
            :disabled="startingGame"
          >
            {{ startingGame ? '开始中...' : '开始游戏' }}
          </button>
        </div>
      </div>
      
      <!-- 手牌显示区域 -->
      <div v-if="room && room.is_started && handCards.length > 0" class="hand-cards-section">
        <h2>我的手牌</h2>
        <div class="hand-cards-grid">
          <div 
            v-for="(card, index) in handCards" 
            :key="index"
            class="card-item"
          >
            {{ card }}
          </div>
        </div>
        <p class="hand-cards-count">共 {{ handCards.length }} 张牌</p>
      </div>
    </div>

    <!-- 邀请好友对话框 -->
    <div v-if="showInviteDialog" class="dialog-overlay" @click.self="closeInviteDialog">
      <div class="dialog-content">
        <div class="dialog-header">
          <h2>邀请好友加入房间
            <span v-if="room" class="invite-limit">
              (还可邀请 {{ 3 - room.player_count }} 人)
            </span>
          </h2>
          <button @click="closeInviteDialog" class="dialog-close-btn">×</button>
        </div>
        <div class="dialog-body">
          <div v-if="loadingFriends" class="loading-text">加载好友列表...</div>
          <div v-else-if="friends.length === 0" class="empty-text">暂无好友可邀请</div>
          <div v-else class="friends-list">
            <div 
              v-for="friend in friends" 
              :key="friend.friend_id"
              class="friend-item"
              :class="{ 'selected': selectedFriendId === friend.friend_id }"
              @click="selectedFriendId = friend.friend_id"
            >
              <div class="friend-info">
                <span class="friend-name">{{ friend.name || `用户${friend.friend_id}` }}</span>
                <span class="friend-id">ID: {{ friend.friend_id }}</span>
              </div>
              <div v-if="selectedFriendId === friend.friend_id" class="check-mark">✓</div>
            </div>
          </div>
        </div>
        <div class="dialog-footer">
          <button @click="closeInviteDialog" class="dialog-cancel-btn" :disabled="inviting">取消</button>
          <button @click="handleInviteFriend" class="dialog-confirm-btn" :disabled="inviting || !selectedFriendId">
            {{ inviting ? '邀请中...' : '发送邀请' }}
          </button>
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
.room-container {
  min-height: 100vh;
  background-size: cover;
  background-position: center;
  background-repeat: no-repeat;
  background-attachment: fixed;
  padding: 20px;
  padding-top: 100px; /* 为固定导航栏留出空间 */
  position: relative;
}

.room-container::before {
  content: '';
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  background: rgba(0, 0, 0, 0.3);
  pointer-events: none;
  z-index: 0;
}

.room-header {
  max-width: 1200px;
  margin: 0 auto 20px;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 20px;
  padding: 20px;
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 12px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.2);
  position: relative;
  z-index: 1;
}

.back-btn {
  padding: 10px 20px;
  background: #f5f5f5;
  color: #333;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: background 0.3s;
}

.back-btn:hover:not(:disabled) {
  background: #e0e0e0;
}

.back-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}

.room-header h1 {
  color: #333;
  font-size: 32px;
  margin: 0;
  flex: 1;
}

.room-content {
  max-width: 1200px;
  margin: 0 auto;
  position: relative;
  z-index: 1;
}

.error-card {
  background: rgba(255, 235, 238, 0.95);
  backdrop-filter: blur(10px);
  border: 1px solid #fcc;
  border-radius: 8px;
  padding: 15px;
  margin-bottom: 20px;
  display: flex;
  justify-content: space-between;
  align-items: center;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.2);
}

.error-text {
  color: #c33;
  margin: 0;
}

.close-btn {
  background: none;
  border: none;
  font-size: 24px;
  color: #c33;
  cursor: pointer;
  padding: 0;
  width: 30px;
  height: 30px;
  display: flex;
  align-items: center;
  justify-content: center;
}

.loading-card {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 12px;
  padding: 40px;
  text-align: center;
  color: #666;
  font-size: 18px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.2);
}

.room-info-section {
  display: flex;
  flex-direction: column;
  gap: 20px;
}

.room-details,
.players-section {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 12px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.2);
  padding: 30px;
}

.room-details h2,
.players-section h2 {
  color: #333;
  font-size: 24px;
  margin-bottom: 20px;
  padding-bottom: 10px;
  border-bottom: 2px solid #e0e0e0;
}

.info-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(200px, 1fr));
  gap: 15px;
}

.info-item {
  display: flex;
  flex-direction: column;
  gap: 5px;
}

.info-label {
  color: #666;
  font-size: 14px;
}

.info-value {
  color: #333;
  font-size: 16px;
  font-weight: 500;
}

.room-type {
  padding: 4px 12px;
  border-radius: 12px;
  font-size: 12px;
  font-weight: 500;
  display: inline-block;
  width: fit-content;
}

.room-type.public {
  background: #e3f2fd;
  color: #1976d2;
}

.room-type.private {
  background: #fce4ec;
  color: #c2185b;
}

.players-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(250px, 1fr));
  gap: 20px;
}

.player-card {
  background: #f9f9f9;
  border-radius: 8px;
  padding: 20px;
  border: 2px solid transparent;
  transition: all 0.3s;
}

.player-card.owner {
  border-color: #ff9800;
  background: #fff3e0;
}

.player-card.current {
  border-color: #2196f3;
  background: #e3f2fd;
}

.player-card.ready {
  border-color: #4caf50;
  background: #e8f5e9;
}

.player-card.empty {
  background: #f5f5f5;
  border-color: #ddd;
  opacity: 0.6;
}

.player-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  margin-bottom: 10px;
}

.player-name {
  color: #333;
  font-size: 18px;
  font-weight: 600;
}

.owner-badge,
.current-badge {
  padding: 4px 8px;
  border-radius: 12px;
  font-size: 12px;
  font-weight: 500;
}

.owner-badge {
  background: #ff9800;
  color: white;
}

.current-badge {
  background: #2196f3;
  color: white;
}

.player-info {
  display: flex;
  flex-direction: column;
  gap: 5px;
}

.player-info p {
  margin: 0;
  color: #666;
  font-size: 14px;
}

.ready-status {
  font-weight: 500;
}

.ready-status.ready {
  color: #4caf50;
}

.ready-status.not-ready {
  color: #999;
}

.empty-text {
  color: #999;
  font-style: italic;
}

.actions-section {
  background: white;
  border-radius: 12px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.1);
  padding: 30px;
  display: flex;
  justify-content: center;
  gap: 20px;
}

.ready-btn,
.invite-btn,
.start-btn {
  padding: 12px 24px;
  border: none;
  border-radius: 8px;
  font-size: 16px;
  font-weight: 500;
  cursor: pointer;
  transition: all 0.3s;
}

.ready-btn {
  background: #2196f3;
  color: white;
}

.ready-btn:hover:not(:disabled) {
  background: #1976d2;
}

.ready-btn.ready {
  background: #4caf50;
}

.ready-btn.ready:hover:not(:disabled) {
  background: #45a049;
}

.ready-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}

.invite-btn {
  background: #9c27b0;
  color: white;
}

.invite-btn:hover:not(:disabled) {
  background: #7b1fa2;
}

.invite-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}

.invite-count {
  font-size: 12px;
  opacity: 0.9;
  margin-left: 4px;
}

.invite-limit {
  font-size: 14px;
  color: #666;
  font-weight: normal;
}

.start-btn {
  background: #ff9800;
  color: white;
  font-size: 18px;
  padding: 15px 30px;
}

.start-btn:hover {
  background: #f57c00;
}

/* 邀请好友对话框样式 */
.dialog-overlay {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  background: rgba(0, 0, 0, 0.5);
  display: flex;
  align-items: center;
  justify-content: center;
  z-index: 2000;
}

.dialog-content {
  background: rgba(255, 255, 255, 0.98);
  backdrop-filter: blur(15px);
  border-radius: 12px;
  width: 90%;
  max-width: 500px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.4);
  position: relative;
  z-index: 2001;
}

.dialog-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  padding: 20px;
  border-bottom: 1px solid #e0e0e0;
}

.dialog-header h2 {
  margin: 0;
  color: #333;
  font-size: 20px;
}

.dialog-close-btn {
  background: none;
  border: none;
  font-size: 28px;
  color: #999;
  cursor: pointer;
  padding: 0;
  width: 30px;
  height: 30px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 50%;
  transition: all 0.3s;
}

.dialog-close-btn:hover {
  background: #f5f5f5;
  color: #333;
}

.dialog-body {
  padding: 20px;
  max-height: 400px;
  overflow-y: auto;
}

.loading-text,
.empty-text {
  text-align: center;
  padding: 40px;
  color: #666;
  font-size: 16px;
}

.friends-list {
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.friend-item {
  display: flex;
  justify-content: space-between;
  align-items: center;
  padding: 15px;
  border: 2px solid #e0e0e0;
  border-radius: 8px;
  cursor: pointer;
  transition: all 0.3s;
}

.friend-item:hover {
  border-color: #9c27b0;
  background: #f3e5f5;
}

.friend-item.selected {
  border-color: #9c27b0;
  background: #e1bee7;
}

.friend-info {
  display: flex;
  flex-direction: column;
  gap: 5px;
}

.friend-name {
  font-weight: 500;
  color: #333;
  font-size: 16px;
}

.friend-id {
  color: #666;
  font-size: 14px;
}

.check-mark {
  color: #9c27b0;
  font-size: 24px;
  font-weight: bold;
}

/* 房间聊天样式 */
.room-chat-section {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 12px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.2);
  padding: 30px;
  display: flex;
  flex-direction: column;
  gap: 15px;
  margin-bottom: 20px;
}

.room-chat-section h2 {
  color: #333;
  font-size: 24px;
  margin: 0;
  padding-bottom: 10px;
  border-bottom: 2px solid #e0e0e0;
}

.room-messages-list {
  min-height: 200px;
  max-height: 400px;
  overflow-y: auto;
  background: #f9f9f9;
  border-radius: 8px;
  padding: 15px;
  border: 1px solid #e0e0e0;
}

.empty-messages {
  text-align: center;
  padding: 40px;
  color: #999;
  font-size: 14px;
}

.messages-list {
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.message-item {
  display: flex;
  align-items: flex-start;
  gap: 10px;
}

.message-item.sent {
  justify-content: flex-end;
}

.message-item.received {
  justify-content: flex-start;
}

.message-content {
  max-width: 70%;
  padding: 10px 15px;
  border-radius: 12px;
  display: flex;
  flex-direction: column;
  gap: 5px;
}

.message-item.sent .message-content {
  background: #2196f3;
  color: white;
  border-bottom-right-radius: 4px;
}

.message-item.received .message-content {
  background: #f5f5f5;
  color: #333;
  border-bottom-left-radius: 4px;
}

.message-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 10px;
  margin-bottom: 4px;
}

.message-user {
  font-weight: 600;
  font-size: 13px;
  opacity: 0.9;
}

.message-item.sent .message-user {
  color: rgba(255, 255, 255, 0.9);
}

.message-item.received .message-user {
  color: #666;
}

.message-time {
  font-size: 11px;
  opacity: 0.7;
}

.message-text {
  margin: 0;
  word-wrap: break-word;
  font-size: 14px;
  line-height: 1.4;
}

.room-message-input {
  display: flex;
  gap: 10px;
  align-items: center;
}

.message-input {
  flex: 1;
  padding: 12px 16px;
  border: 2px solid #e0e0e0;
  border-radius: 8px;
  font-size: 14px;
  transition: border-color 0.3s;
}

.message-input:focus {
  outline: none;
  border-color: #2196f3;
}

.message-input:disabled {
  background: #f5f5f5;
  cursor: not-allowed;
}

.send-btn {
  padding: 12px 24px;
  background: #2196f3;
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: background 0.3s;
}

.send-btn:hover:not(:disabled) {
  background: #1976d2;
}

.send-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}

.dialog-footer {
  display: flex;
  justify-content: flex-end;
  gap: 10px;
  padding: 20px;
  border-top: 1px solid #e0e0e0;
}

.dialog-cancel-btn,
.dialog-confirm-btn {
  padding: 10px 20px;
  border: none;
  border-radius: 6px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: all 0.3s;
}

.dialog-cancel-btn {
  background: #f5f5f5;
  color: #333;
}

.dialog-cancel-btn:hover:not(:disabled) {
  background: #e0e0e0;
}

.dialog-confirm-btn {
  background: #9c27b0;
  color: white;
}

.dialog-confirm-btn:hover:not(:disabled) {
  background: #7b1fa2;
}

.dialog-cancel-btn:disabled,
.dialog-confirm-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}
</style>
