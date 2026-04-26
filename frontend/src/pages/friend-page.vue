<script setup>
import { ref, onMounted, onBeforeUnmount, computed, nextTick, watch } from 'vue'
import {
  getFriendList,
  searchUser,
  sendFriendRequest,
  acceptFriendRequest,
  rejectFriendRequest,
  removeFriend,
  updateFriendRemark,
  sendFriendMessage,
  getChatHistory,
  getProfile,
  acceptRoomInvite
} from '../utils/api.js'
import searchIcon from '../assets/icon/搜索.png'
import refreshIcon from '../assets/icon/刷新.png'
import backImg from '../assets/bgImg/back.jpg'

const emit = defineEmits(['back-to-home', 'token-expired', 'enter-room'])

// 状态管理
const loading = ref(false)
const error = ref(null)
const friends = ref([])
const searchUid = ref('')
const searchResult = ref(null)
const searching = ref(false)
const selectedFriend = ref(null)
const chatMessages = ref([])
const messageInput = ref('')
const sendingMessage = ref(false)
const loadingHistory = ref(false)
const showRemarkDialog = ref(false)
const editingRemark = ref({ friendId: null, remark: '' })
const updatingRemark = ref(false)
const currentUserId = ref(null)  // 当前用户ID
const chatPollTimer = ref(null)  // 聊天轮询定时器
const POLL_INTERVAL = 2000  // 轮询间隔：2秒
const earliestMessageIndex = ref(0)  // 最早消息的索引，用于加载更早的消息
const loadingOlderMessages = ref(false)  // 是否正在加载更早的消息
const hasMoreMessages = ref(true)  // 是否还有更早的消息
const conversations = ref([])  // 会话列表，包含好友信息和最后一条消息
const showSearchDialog = ref(false)  // 是否显示搜索对话框
const showPendingDialog = ref(false)  // 是否显示待处理请求列表

// 计算属性：已接受的好友和待处理的好友请求
const acceptedFriends = computed(() => {
  return friends.value.filter(f => f.status === 1)
})

const pendingFriends = computed(() => {
  return friends.value.filter(f => f.status === 0)
})

// 计算属性：排序后的会话列表（按最后消息时间降序）
const sortedConversations = computed(() => {
  return [...conversations.value].sort((a, b) => {
    const timeA = a.lastMessage?.timestamp || a.created_at || 0
    const timeB = b.lastMessage?.timestamp || b.created_at || 0
    return timeB - timeA  // 降序：最新的在前
  })
})

// 加载好友列表
const loadFriendList = async () => {
  loading.value = true
  error.value = null
  try {
    const data = await getFriendList()
    friends.value = data.friends || []
    // 为每个好友创建会话并加载最后一条消息
    await loadConversations()
  } catch (err) {
    console.error('获取好友列表失败:', err)
    if (err.status === 401) {
      error.value = '登录已过期，请重新登录'
      setTimeout(() => {
        emit('token-expired')
      }, 1500)
    } else {
      error.value = err.data?.message || err.message || '获取好友列表失败'
    }
  } finally {
    loading.value = false
  }
}

// 加载会话列表（为每个好友获取最后一条消息）
const loadConversations = async () => {
  const accepted = acceptedFriends.value
  conversations.value = []
  
  for (const friend of accepted) {
    try {
      const data = await getChatHistory(friend.friend_id)
      const messages = data.messages || []
      const lastMessage = messages.length > 0 ? messages[messages.length - 1] : null
      
      conversations.value.push({
        ...friend,
        lastMessage: lastMessage,
        unreadCount: 0  // 可以后续实现未读数统计
      })
    } catch (err) {
      console.error(`获取好友 ${friend.friend_id} 的消息失败:`, err)
      // 即使获取消息失败，也添加会话（没有最后消息）
      conversations.value.push({
        ...friend,
        lastMessage: null,
        unreadCount: 0
      })
    }
  }
}

// 更新选中好友的最后消息
const updateConversationLastMessage = async (friendId) => {
  const conversation = conversations.value.find(c => c.friend_id === friendId)
  if (!conversation) return
  
  try {
    const data = await getChatHistory(friendId)
    const messages = data.messages || []
    conversation.lastMessage = messages.length > 0 ? messages[messages.length - 1] : null
  } catch (err) {
    console.error(`更新好友 ${friendId} 的最后消息失败:`, err)
  }
}

// 搜索用户
const handleSearch = async () => {
  if (!searchUid.value || isNaN(parseInt(searchUid.value))) {
    error.value = '请输入有效的用户ID'
    return
  }

  searching.value = true
  error.value = null
  searchResult.value = null

  try {
    const data = await searchUser(parseInt(searchUid.value))
    searchResult.value = data
  } catch (err) {
    console.error('搜索用户失败:', err)
    if (err.status === 401) {
      error.value = '登录已过期，请重新登录'
      setTimeout(() => {
        emit('token-expired')
      }, 1500)
    } else if (err.status === 404) {
      error.value = '用户不存在'
      searchResult.value = null
    } else {
      error.value = err.data?.message || err.message || '搜索用户失败'
    }
  } finally {
    searching.value = false
  }
}

// 发送好友请求
const handleSendRequest = async (uid2) => {
  try {
    await sendFriendRequest(uid2)
    alert('好友请求发送成功')
    searchResult.value = null
    searchUid.value = ''
    await loadFriendList()
  } catch (err) {
    console.error('发送好友请求失败:', err)
    alert(err.data?.message || err.message || '发送好友请求失败')
  }
}

// 接受好友请求
const handleAccept = async (friendId) => {
  try {
    await acceptFriendRequest(friendId)
    alert('好友请求已接受')
    await loadFriendList()
  } catch (err) {
    console.error('接受好友请求失败:', err)
    alert(err.data?.message || err.message || '接受好友请求失败')
  }
}

// 拒绝好友请求
const handleReject = async (friendId) => {
  if (!confirm('确定要拒绝这个好友请求吗？')) {
    return
  }
  try {
    await rejectFriendRequest(friendId)
    alert('好友请求已拒绝')
    await loadFriendList()
  } catch (err) {
    console.error('拒绝好友请求失败:', err)
    alert(err.data?.message || err.message || '拒绝好友请求失败')
  }
}

// 删除好友
const handleRemove = async (friendId) => {
  if (!confirm('确定要删除这个好友吗？')) {
    return
  }
  try {
    await removeFriend(friendId)
    alert('好友已删除')
    await loadFriendList()
    if (selectedFriend.value && selectedFriend.value.friend_id === friendId) {
      selectedFriend.value = null
      showChatDialog.value = false
    }
  } catch (err) {
    console.error('删除好友失败:', err)
    alert(err.data?.message || err.message || '删除好友失败')
  }
}

// 打开修改备注对话框
const openRemarkDialog = (friend) => {
  editingRemark.value = {
    friendId: friend.friend_id,
    remark: friend.remark || ''
  }
  showRemarkDialog.value = true
}

// 保存备注
const saveRemark = async () => {
  if (!editingRemark.value.friendId) return

  updatingRemark.value = true
  try {
    await updateFriendRemark(editingRemark.value.friendId, editingRemark.value.remark)
    alert('备注更新成功')
    showRemarkDialog.value = false
    await loadFriendList()
  } catch (err) {
    console.error('更新备注失败:', err)
    alert(err.data?.message || err.message || '更新备注失败')
  } finally {
    updatingRemark.value = false
  }
}

// 加载当前用户信息
const loadCurrentUser = async () => {
  try {
    const data = await getProfile()
    currentUserId.value = data.uid
  } catch (err) {
    console.error('获取用户信息失败:', err)
    if (err.status === 401) {
      emit('token-expired')
    }
  }
}

// 滚动到底部
const scrollToBottom = (force = false) => {
  const chatBody = document.querySelector('.chat-content')
  if (!chatBody) {
    console.warn('chat-content 元素不存在')
    return
  }
  
  // 使用 requestAnimationFrame 确保 DOM 完全渲染后再滚动
  const doScroll = () => {
    // 滚动到最底部（scrollHeight 是内容总高度）
    chatBody.scrollTop = chatBody.scrollHeight
    console.log('滚动到底部:', {
      scrollTop: chatBody.scrollTop,
      scrollHeight: chatBody.scrollHeight,
      clientHeight: chatBody.clientHeight
    })
  }
  
  if (force) {
    // 强制立即滚动
    doScroll()
  } else {
    // 等待下一帧再滚动，确保 DOM 已更新
    requestAnimationFrame(() => {
      doScroll()
    })
  }
}

// 启动聊天轮询
const startChatPolling = () => {
  // 清除之前的定时器（如果存在）
  if (chatPollTimer.value) {
    clearInterval(chatPollTimer.value)
    chatPollTimer.value = null
  }
  
  // 启动新的定时器（使用静默检查，只添加新消息）
  chatPollTimer.value = setInterval(async () => {
    if (selectedFriend.value) {
      // 静默检查并添加新消息，不会导致页面闪烁
      await checkAndAddNewMessages()
      // 同时更新会话列表的最后消息
      if (selectedFriend.value) {
        await updateConversationLastMessage(selectedFriend.value.friend_id)
      }
    }
  }, POLL_INTERVAL)
}

// 停止聊天轮询
const stopChatPolling = () => {
  if (chatPollTimer.value) {
    clearInterval(chatPollTimer.value)
    chatPollTimer.value = null
  }
}

// 打开聊天（选择会话）
const openChat = async (friend) => {
  // 停止之前的轮询
  stopChatPolling()
  
  // 重置状态
  selectedFriend.value = friend
  chatMessages.value = []
  earliestMessageIndex.value = 0  // 重置索引
  hasMoreMessages.value = true  // 重置标志
  messageInput.value = ''  // 清空输入框
  
  // 等待 Vue 响应式更新完成，确保聊天窗口已经渲染
  await nextTick()
  
  // 加载聊天历史（loadChatHistory 内部会处理滚动到底部）
  await loadChatHistory()
  
  // 启动轮询
  startChatPolling()
}

// 加载聊天历史（完整刷新）
const loadChatHistory = async (silent = false) => {
  if (!selectedFriend.value) return

  if (!silent) {
    loadingHistory.value = true
  }
  try {
    // start_index=0 表示获取最新消息
    const data = await getChatHistory(selectedFriend.value.friend_id, 0)
    const backendMessages = data.messages || []
    
    // 后端返回的消息是从新到旧的顺序（messages[0]是最新的）
    // 需要反转成从旧到新的顺序（旧的在前面，新的在后面），这样显示时最新的在底部
    const newMessages = [...backendMessages].reverse()
    
    // 保存 start_index（最旧消息的索引）
    // 这个索引用于加载更早的消息：如果索引>0，说明还有更早的消息
    if (data.start_index !== undefined) {
      earliestMessageIndex.value = data.start_index
      hasMoreMessages.value = data.start_index > 0
    } else {
      earliestMessageIndex.value = 0
      hasMoreMessages.value = false
    }
    
    // 更新消息列表（确保顺序：从旧到新）
    chatMessages.value = newMessages
    
    console.log('加载消息历史:', {
      count: newMessages.length,
      earliestIndex: earliestMessageIndex.value,
      hasMore: hasMoreMessages.value,
      firstMsg: newMessages[0]?.message,
      lastMsg: newMessages[newMessages.length - 1]?.message
    })
  } catch (err) {
    console.error('获取聊天历史失败:', err)
    if (!silent) {
      alert(err.data?.message || err.message || '获取聊天历史失败')
    }
  } finally {
    if (!silent) {
      loadingHistory.value = false
      // 等待 loadingHistory 状态更新和 DOM 渲染完成后再滚动到底部
      await nextTick()
      
      // 使用多重延迟确保 DOM 完全渲染后再滚动到底部
      // 需要等待消息列表完全渲染
      requestAnimationFrame(() => {
        setTimeout(() => {
          scrollToBottom(true)
          // 再次延迟，确保所有消息气泡都已渲染
          requestAnimationFrame(() => {
            scrollToBottom(true)
            // 最后一次延迟，确保滚动位置稳定
            setTimeout(() => {
              scrollToBottom(true)
            }, 50)
          })
        }, 100)
      })
    }
  }
}

// 加载更早的消息（滚动到顶部时调用）
const loadOlderMessages = async () => {
  if (!selectedFriend.value || loadingOlderMessages.value || !hasMoreMessages.value) {
    return
  }

  // 如果没有更早的消息索引，无法加载
  if (earliestMessageIndex.value === 0) {
    hasMoreMessages.value = false
    return
  }

  loadingOlderMessages.value = true
  
  try {
    // 保存当前滚动位置和高度
    const chatBody = document.querySelector('.chat-content')
    if (!chatBody) {
      loadingOlderMessages.value = false
      return
    }
    
    const oldScrollHeight = chatBody.scrollHeight
    const oldScrollTop = chatBody.scrollTop
    
    // 计算要获取的更早消息的起始索引
    // earliestMessageIndex 是当前最旧消息的索引
    // 要获取更早的消息，应该从 earliestMessageIndex - limit 开始
    // 但如果 earliestMessageIndex < limit，则从 0 开始
    const limit = 20
    const newStartIndex = earliestMessageIndex.value >= limit 
      ? earliestMessageIndex.value - limit 
      : 0
    
    // 如果 newStartIndex 已经是 0，且 earliestMessageIndex 也是 0，说明没有更早的消息了
    if (newStartIndex === 0 && earliestMessageIndex.value === 0) {
      hasMoreMessages.value = false
      loadingOlderMessages.value = false
      return
    }
    
    console.log('加载更早的消息:', {
      currentEarliestIndex: earliestMessageIndex.value,
      newStartIndex: newStartIndex,
      willLoadFrom: newStartIndex,
      willLoadTo: newStartIndex + limit - 1
    })
    
    // 获取更早的消息（从 newStartIndex 开始，按时间正序读取20条）
    // 后端会返回从索引 newStartIndex 开始的 limit 条消息，按时间正序排列
    const data = await getChatHistory(selectedFriend.value.friend_id, newStartIndex)
    const olderMessages = data.messages || []
    
    if (olderMessages.length === 0) {
      // 没有更多消息了
      hasMoreMessages.value = false
      loadingOlderMessages.value = false
      return
    }
    
    // 创建消息唯一标识集合（用于去重）
    // 使用 timestamp + from_uid + message 前50字符作为唯一标识
    const existingMessageKeys = new Set()
    chatMessages.value.forEach(msg => {
      const key = `${msg.timestamp}-${msg.from_uid}-${msg.message.substring(0, 50)}`
      existingMessageKeys.add(key)
    })
    
    // 过滤出真正的新消息（不在现有消息列表中的）
    // olderMessages 是按时间正序排列的（从旧到新）
    const newOlderMessages = olderMessages.filter(msg => {
      const key = `${msg.timestamp}-${msg.from_uid}-${msg.message.substring(0, 50)}`
      return !existingMessageKeys.has(key)
    })
    
    if (newOlderMessages.length === 0) {
      // 所有消息都已存在，说明已经加载过了，更新索引
      earliestMessageIndex.value = newStartIndex
      hasMoreMessages.value = newStartIndex > 0
      loadingOlderMessages.value = false
      console.log('所有消息都已存在，更新索引:', { newEarliestIndex: earliestMessageIndex.value })
      return
    }
    
    // 将更早的消息添加到数组开头（因为它们是更旧的消息）
    // olderMessages 已经是按时间正序（从旧到新），所以 newOlderMessages 也是按时间正序
    // 直接添加到开头即可
    chatMessages.value.unshift(...newOlderMessages)
    
    // 更新 earliestMessageIndex（当前最旧消息的索引）
    // 新加载的消息中最旧的是 newStartIndex
    earliestMessageIndex.value = newStartIndex
    hasMoreMessages.value = newStartIndex > 0
    
    console.log('加载更早消息完成:', {
      loadedCount: newOlderMessages.length,
      totalCount: chatMessages.value.length,
      newEarliestIndex: earliestMessageIndex.value,
      hasMore: hasMoreMessages.value
    })
    
    // 恢复滚动位置（保持用户看到的内容不变）
    await nextTick()
    const newScrollHeight = chatBody.scrollHeight
    const heightDiff = newScrollHeight - oldScrollHeight
    if (heightDiff > 0) {
      chatBody.scrollTop = oldScrollTop + heightDiff
    }
  } catch (err) {
    console.error('加载更早的消息失败:', err)
    hasMoreMessages.value = false
  } finally {
    loadingOlderMessages.value = false
  }
}

// 处理聊天框滚动事件
const handleChatScroll = (event) => {
  const chatBody = event.target
  if (!chatBody) return
  
  // 当滚动到顶部附近（距离顶部小于100px）时，加载更早的消息
  if (chatBody.scrollTop < 100 && hasMoreMessages.value && !loadingOlderMessages.value) {
    loadOlderMessages()
  }
}

// 检查并添加新消息（用于轮询，只添加新消息，不替换整个数组）
const checkAndAddNewMessages = async () => {
  if (!selectedFriend.value) return

  try {
    // 获取最新消息（start_index=0）
    const data = await getChatHistory(selectedFriend.value.friend_id, 0)
    const backendMessages = data.messages || []
    
    if (backendMessages.length === 0) return
    
    // 后端返回的消息是从新到旧的顺序，反转成从旧到新
    const allMessages = [...backendMessages].reverse()
    
    // 如果当前没有消息，直接使用完整加载
    if (chatMessages.value.length === 0) {
      chatMessages.value = allMessages
      if (data.start_index !== undefined) {
        earliestMessageIndex.value = data.start_index
        hasMoreMessages.value = data.start_index > 0
      }
      await nextTick()
      scrollToBottom(true)
      return
    }
    
    // 创建现有消息的唯一标识集合（用于去重）
    const existingMessageKeys = new Set()
    chatMessages.value.forEach(msg => {
      const key = `${msg.timestamp}-${msg.from_uid}-${msg.message.substring(0, 50)}`
      existingMessageKeys.add(key)
    })
    
    // 获取当前最新消息的时间戳
    const currentLatestMessage = chatMessages.value[chatMessages.value.length - 1]
    const currentLatestTimestamp = currentLatestMessage ? currentLatestMessage.timestamp : 0
    
    // 查找真正的新消息（时间戳大于当前最新消息，且不在现有列表中）
    const newMessages = []
    for (const msg of allMessages) {
      const key = `${msg.timestamp}-${msg.from_uid}-${msg.message.substring(0, 50)}`
      if (msg.timestamp > currentLatestTimestamp && !existingMessageKeys.has(key)) {
        newMessages.push(msg) // 添加到末尾，因为allMessages已经是按时间顺序（从旧到新）
      }
    }
    
    // 如果有新消息，添加到数组末尾
    if (newMessages.length > 0) {
      // 检查是否在底部（允许50px的误差）
      const chatBody = document.querySelector('.chat-content')
      const wasAtBottom = chatBody && 
        (chatBody.scrollHeight - chatBody.scrollTop - chatBody.clientHeight < 50)
      
      // 添加新消息
      chatMessages.value.push(...newMessages)
      
      // 如果之前在底部，滚动到底部
      if (wasAtBottom) {
        await nextTick()
        scrollToBottom(true)
      }
      
      // 更新会话的最后消息
      if (selectedFriend.value && newMessages.length > 0) {
        const latestNewMessage = newMessages[newMessages.length - 1]
        const conversation = conversations.value.find(c => c.friend_id === selectedFriend.value.friend_id)
        if (conversation) {
          conversation.lastMessage = latestNewMessage
        }
      }
      
      console.log('添加新消息:', {
        count: newMessages.length,
        totalCount: chatMessages.value.length
      })
    }
  } catch (err) {
    console.error('检查新消息失败:', err)
    // 静默失败，不显示错误提示
  }
}

// 发送消息 - 乐观更新版本
const handleSendMessage = async () => {
  if (!messageInput.value.trim() || !selectedFriend.value) return

  // 确保有当前用户ID
  if (!currentUserId.value) {
    await loadCurrentUser()
    if (!currentUserId.value) {
      alert('无法获取用户信息，请重新登录')
      return
    }
  }

  const messageText = messageInput.value.trim()
  sendingMessage.value = true
  
  // 乐观更新：立即在界面上显示发送的消息
  const tempMessage = {
    message: messageText,
    timestamp: Math.floor(Date.now() / 1000), // 当前时间戳
    from_uid: currentUserId.value,
    to_uid: selectedFriend.value.friend_id
  }
  chatMessages.value.push(tempMessage) // 立即添加到消息列表
  messageInput.value = '' // 清空输入框
  
  // 滚动到底部显示新消息
  await nextTick()
  scrollToBottom()
  
  try {
    await sendFriendMessage(selectedFriend.value.friend_id, messageText)
    // 发送成功后，延迟检查新消息以确保数据一致性
    // 使用静默模式，只检查并添加新消息，不重新加载整个列表
    setTimeout(async () => {
      // 使用静默检查，只添加新消息，保持滚动位置
      await checkAndAddNewMessages()
      // 确保滚动到底部（因为用户刚发送了消息，应该在底部）
      await nextTick()
      scrollToBottom()
      // 更新会话列表的最后消息
      if (selectedFriend.value) {
        await updateConversationLastMessage(selectedFriend.value.friend_id)
      }
    }, 500) // 500ms延迟，给后端足够时间写入
  } catch (err) {
    console.error('发送消息失败:', err)
    // 发送失败，移除乐观更新的消息
    const index = chatMessages.value.findIndex(msg => 
      msg.message === tempMessage.message && 
      msg.timestamp === tempMessage.timestamp &&
      msg.from_uid === tempMessage.from_uid
    )
    if (index !== -1) {
      chatMessages.value.splice(index, 1)
    }
    alert(err.data?.message || err.message || '发送消息失败')
  } finally {
    sendingMessage.value = false
  }
}

// 格式化时间戳（完整格式）
const formatTime = (timestamp) => {
  if (!timestamp) return ''
  const date = new Date(timestamp * 1000)
  return date.toLocaleString('zh-CN')
}

// 格式化时间戳（简短格式，用于会话列表）
const formatTimeShort = (timestamp) => {
  if (!timestamp) return ''
  const now = new Date()
  const date = new Date(timestamp * 1000)
  const diff = now - date
  const days = Math.floor(diff / (1000 * 60 * 60 * 24))
  
  if (days === 0) {
    // 今天：显示时间
    return date.toLocaleTimeString('zh-CN', { hour: '2-digit', minute: '2-digit' })
  } else if (days === 1) {
    // 昨天
    return '昨天 ' + date.toLocaleTimeString('zh-CN', { hour: '2-digit', minute: '2-digit' })
  } else if (days < 7) {
    // 一周内：显示星期几
    const weekdays = ['星期日', '星期一', '星期二', '星期三', '星期四', '星期五', '星期六']
    return weekdays[date.getDay()]
  } else {
    // 更早：显示日期
    return date.toLocaleDateString('zh-CN', { month: '2-digit', day: '2-digit' })
  }
}

// 获取最后消息预览
const getLastMessagePreview = (conversation) => {
  if (!conversation.lastMessage) return '暂无消息'
  const msg = conversation.lastMessage.message
  // 如果是房间邀请，显示特殊提示
  if (isRoomInvite(msg)) {
    return '🎮 房间邀请'
  }
  // 限制长度
  if (msg.length > 30) {
    return msg.substring(0, 30) + '...'
  }
  return msg
}

// 格式化好友状态
const formatStatus = (status) => {
  return status === 1 ? '已接受' : '待处理'
}

// 获取好友显示名称
// 优先级：用户名称 > 默认"用户ID"
// 注意：备注不应该影响显示名称，备注只是额外信息
const getFriendDisplayName = (friend) => {
  // 优先显示用户名称
  if (friend.name && friend.name.trim()) {
    return friend.name
  }
  // 如果没有用户名称，显示默认的"用户ID"
  return `用户${friend.friend_id}`
}

// 检查消息是否是房间邀请
const isRoomInvite = (message) => {
  try {
    const parsed = JSON.parse(message)
    return parsed && parsed.type === 'room_invite' && parsed.room_id
  } catch (e) {
    return false
  }
}

// 获取房间邀请信息
const getRoomInviteInfo = (message) => {
  try {
    const parsed = JSON.parse(message)
    if (parsed && parsed.type === 'room_invite' && parsed.room_id) {
      return parsed.room_id
    }
  } catch (e) {
    return null
  }
  return null
}

// 接受房间邀请
const handleAcceptInvite = async (roomId) => {
  try {
    await acceptRoomInvite(roomId)
    alert('已加入房间！')
    // 触发事件，让父组件跳转到房间页面
    emit('enter-room', roomId)
  } catch (err) {
    console.error('接受邀请失败:', err)
    alert(err.data?.message || err.message || '接受邀请失败')
  }
}

// 监听选中好友变化，切换时重新加载
watch(selectedFriend, (newVal, oldVal) => {
  if (!newVal) {
    stopChatPolling()
  }
})

onMounted(async () => {
  await loadCurrentUser()  // 加载当前用户ID
  await loadFriendList()
})

// 组件销毁时清除定时器
onBeforeUnmount(() => {
  stopChatPolling()
})
</script>

<template>
  <div class="friend-page" :style="{ backgroundImage: `url(${backImg})` }">
    <!-- 背景遮罩 -->
    <div class="page-overlay"></div>
    
    <!-- 错误提示 -->
    <div v-if="error" class="error-toast">
      <span>{{ error }}</span>
      <button @click="error = null" class="error-close">×</button>
    </div>

    <!-- 主容器：左右分栏 -->
    <div class="main-container">
      <!-- 左侧：会话列表 -->
      <div class="conversation-sidebar">
        <!-- 顶部工具栏 -->
        <div class="sidebar-header">
          <button @click="$emit('back-to-home')" class="back-btn">←</button>
          <h2 class="sidebar-title">消息</h2>
          <button @click="showSearchDialog = true" class="search-icon-btn" title="搜索用户">
            <img :src="searchIcon" alt="搜索" class="icon-img" />
          </button>
          <button @click="loadFriendList" class="refresh-btn" title="刷新">
            <img :src="refreshIcon" alt="刷新" class="icon-img" />
          </button>
        </div>

        <!-- 搜索框 -->
        <div class="search-bar">
          <input
            v-model="searchUid"
            type="number"
            placeholder="Q 搜索"
            class="search-input"
            @keyup.enter="handleSearch"
          />
          <button @click="showSearchDialog = true" class="add-friend-icon" title="添加好友">+</button>
        </div>

        <!-- 会话列表 -->
        <div class="conversation-list">
          <div v-if="loading && conversations.length === 0" class="loading-state">
            <div class="spinner"></div>
            <p>加载中...</p>
          </div>
          <div v-else-if="sortedConversations.length === 0" class="empty-state">
            <p>暂无会话</p>
          </div>
          <div
            v-for="conv in sortedConversations"
            :key="conv.friend_id"
            :class="['conversation-item', { active: selectedFriend?.friend_id === conv.friend_id }]"
            @click="openChat(conv)"
          >
            <!-- 头像 -->
            <div class="conversation-avatar">
              {{ getFriendDisplayName(conv).charAt(0) }}
            </div>
            <!-- 会话信息 -->
            <div class="conversation-info">
              <div class="conversation-header">
                <span class="conversation-name">{{ getFriendDisplayName(conv) }}</span>
                <span class="conversation-time">{{ formatTimeShort(conv.lastMessage?.timestamp || conv.created_at) }}</span>
              </div>
              <div class="conversation-preview">
                <span class="preview-text">{{ getLastMessagePreview(conv) }}</span>
                <span v-if="conv.unreadCount > 0" class="unread-badge">{{ conv.unreadCount > 99 ? '99+' : conv.unreadCount }}</span>
              </div>
            </div>
          </div>
        </div>

        <!-- 待处理的好友请求提示 -->
        <div v-if="pendingFriends.length > 0" class="pending-requests">
          <div class="pending-header" @click="showPendingDialog = !showPendingDialog">
            <span>待处理的好友请求 ({{ pendingFriends.length }})</span>
            <span class="toggle-icon">{{ showPendingDialog ? '▼' : '▶' }}</span>
          </div>
          <div v-if="showPendingDialog" class="pending-list">
            <div v-for="friend in pendingFriends" :key="friend.friend_id" class="pending-item">
              <span>{{ getFriendDisplayName(friend) }}</span>
              <div class="pending-actions">
                <button @click.stop="handleAccept(friend.friend_id)" class="accept-btn-small">接受</button>
                <button @click.stop="handleReject(friend.friend_id)" class="reject-btn-small">拒绝</button>
              </div>
            </div>
          </div>
        </div>
      </div>

      <!-- 右侧：聊天窗口 -->
      <div class="chat-window">
        <div v-if="!selectedFriend" class="chat-placeholder">
          <div class="placeholder-content">
            <div class="placeholder-icon">💬</div>
            <p>选择一个会话开始聊天</p>
          </div>
        </div>
        <div v-else class="chat-container">
          <!-- 聊天头部 -->
          <div class="chat-header">
            <div class="chat-header-info">
              <div class="chat-avatar-small">
                {{ getFriendDisplayName(selectedFriend).charAt(0) }}
              </div>
              <div class="chat-title">
                <h3>{{ getFriendDisplayName(selectedFriend) }}</h3>
              </div>
            </div>
            <div class="chat-header-actions">
              <button @click="openRemarkDialog(selectedFriend)" class="header-action-btn" title="设置备注">👤</button>
              <button @click="handleRemove(selectedFriend.friend_id)" class="header-action-btn" title="删除好友">🗑️</button>
            </div>
          </div>

          <!-- 聊天内容区域 -->
          <div class="chat-content" @scroll="handleChatScroll">
            <div v-if="loadingOlderMessages" class="loading-older-messages">
              <span>加载更早的消息...</span>
            </div>
            <div v-if="loadingHistory" class="loading-messages">
              <div class="spinner"></div>
              <span>加载中...</span>
            </div>
            <div v-else-if="chatMessages.length === 0" class="empty-messages">
              <p>暂无消息，开始聊天吧！</p>
            </div>
            <div v-else class="messages-list">
              <div
                v-for="(msg, index) in chatMessages"
                :key="`${msg.timestamp}-${index}-${msg.from_uid}`"
                :class="['message-bubble', msg.from_uid === selectedFriend.friend_id ? 'received' : 'sent']"
              >
                <!-- 房间邀请消息 -->
                <div v-if="isRoomInvite(msg.message)" class="invite-message-card">
                  <div class="invite-icon-large">🎮</div>
                  <div class="invite-info">
                    <div class="invite-title">房间邀请</div>
                    <div class="invite-desc">邀请您加入房间 #{{ getRoomInviteInfo(msg.message) }}</div>
                    <button
                      v-if="msg.from_uid === selectedFriend.friend_id"
                      @click="handleAcceptInvite(getRoomInviteInfo(msg.message))"
                      class="accept-invite-button"
                    >
                      接受邀请
                    </button>
                  </div>
                  <div class="message-time-small">{{ formatTime(msg.timestamp) }}</div>
                </div>
                <!-- 普通消息 -->
                <div v-else class="message-content-wrapper">
                  <div class="message-text-content">{{ msg.message }}</div>
                  <div class="message-time-small">{{ formatTime(msg.timestamp) }}</div>
                </div>
              </div>
            </div>
          </div>

          <!-- 输入区域 -->
          <div class="chat-input-area">
            <div class="input-wrapper">
              <textarea
                v-model="messageInput"
                class="message-textarea"
                placeholder="输入消息..."
                rows="3"
                @keydown.enter.exact.prevent="handleSendMessage"
                @keydown.shift.enter="true"
                :disabled="sendingMessage"
              ></textarea>
            </div>
            <div class="send-area">
              <button
                @click="handleSendMessage"
                class="send-button"
                :disabled="sendingMessage || !messageInput.trim()"
              >
                {{ sendingMessage ? '发送中...' : '发送' }}
              </button>
            </div>
          </div>
        </div>
      </div>
    </div>

    <!-- 搜索对话框 -->
    <div v-if="showSearchDialog" class="dialog-overlay" @click.self="showSearchDialog = false">
      <div class="dialog-content">
        <div class="dialog-header">
          <h2>搜索用户</h2>
          <button @click="showSearchDialog = false" class="dialog-close-btn">×</button>
        </div>
        <div class="dialog-body">
          <div class="form-group">
            <label>用户ID：</label>
            <input
              v-model="searchUid"
              type="number"
              class="form-input"
              placeholder="请输入用户ID"
              @keyup.enter="handleSearch"
            />
          </div>
          <div v-if="searchResult" class="search-result">
            <div class="user-card">
              <div class="user-info">
                <h3>{{ searchResult.name || `用户${searchResult.uid}` }}</h3>
                <p>ID: {{ searchResult.uid }}</p>
                <p v-if="searchResult.age">年龄: {{ searchResult.age }}</p>
                <p v-if="searchResult.sex !== undefined">
                  性别: {{ searchResult.sex === 1 ? '男' : searchResult.sex === 2 ? '女' : '未知' }}
                </p>
              </div>
              <button
                @click="handleSendRequest(searchResult.uid)"
                class="add-friend-btn"
              >
                添加好友
              </button>
            </div>
          </div>
        </div>
        <div class="dialog-footer">
          <button @click="showSearchDialog = false" class="dialog-cancel-btn">关闭</button>
          <button @click="handleSearch" class="dialog-confirm-btn" :disabled="searching || !searchUid">
            {{ searching ? '搜索中...' : '搜索' }}
          </button>
        </div>
      </div>
    </div>

    <!-- 修改备注对话框 -->
    <div v-if="showRemarkDialog" class="dialog-overlay" @click.self="showRemarkDialog = false">
      <div class="dialog-content">
        <div class="dialog-header">
          <h2>修改备注</h2>
          <button @click="showRemarkDialog = false" class="dialog-close-btn">×</button>
        </div>
        <div class="dialog-body">
          <div class="form-group">
            <label>备注名称：</label>
            <input
              v-model="editingRemark.remark"
              type="text"
              class="form-input"
              placeholder="请输入备注名称（最多63个字符）"
              maxlength="63"
              :disabled="updatingRemark"
            />
          </div>
        </div>
        <div class="dialog-footer">
          <button @click="showRemarkDialog = false" class="dialog-cancel-btn" :disabled="updatingRemark">取消</button>
          <button @click="saveRemark" class="dialog-confirm-btn" :disabled="updatingRemark">
            {{ updatingRemark ? '保存中...' : '保存' }}
          </button>
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
/* QQ风格的好友聊天页面 */
.friend-page {
  width: 100vw;
  height: 100vh;
  display: flex;
  flex-direction: column;
  background-size: cover;
  background-position: center;
  background-repeat: no-repeat;
  background-attachment: fixed;
  overflow: hidden;
  padding-top: 80px; /* 为导航栏留空间 */
  position: relative;
}

.page-overlay {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  background: rgba(0, 0, 0, 0.3);
  pointer-events: none;
  z-index: 0;
}

/* 错误提示 */
.error-toast {
  position: fixed;
  top: 100px;
  left: 50%;
  transform: translateX(-50%);
  background: rgba(255, 68, 68, 0.95);
  backdrop-filter: blur(10px);
  color: white;
  padding: 12px 24px;
  border-radius: 8px;
  box-shadow: 0 4px 12px rgba(0, 0, 0, 0.3);
  z-index: 2000;
  display: flex;
  align-items: center;
  gap: 12px;
}

.error-close {
  background: none;
  border: none;
  color: white;
  font-size: 20px;
  cursor: pointer;
  padding: 0;
  width: 24px;
  height: 24px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 50%;
  transition: background 0.2s;
}

.error-close:hover {
  background: rgba(255, 255, 255, 0.2);
}

/* 主容器：左右分栏 */
.main-container {
  display: flex;
  width: 100%;
  height: calc(100vh - 80px);
  overflow: hidden;
  position: relative;
  z-index: 1;
}

/* 左侧：会话列表侧边栏 */
.conversation-sidebar {
  width: 360px;
  min-width: 300px;
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-right: 1px solid rgba(0, 0, 0, 0.1);
  display: flex;
  flex-direction: column;
  height: 100%;
  overflow: hidden;
  box-shadow: 2px 0 10px rgba(0, 0, 0, 0.1);
}

.sidebar-header {
  height: 60px;
  background: rgba(255, 255, 255, 0.9);
  backdrop-filter: blur(5px);
  border-bottom: 1px solid rgba(0, 0, 0, 0.1);
  display: flex;
  align-items: center;
  padding: 0 16px;
  gap: 12px;
}

.sidebar-title {
  flex: 1;
  margin: 0;
  font-size: 18px;
  font-weight: 600;
  color: #333;
}

.back-btn,
.search-icon-btn,
.refresh-btn {
  width: 32px;
  height: 32px;
  border: none;
  background: transparent;
  border-radius: 6px;
  cursor: pointer;
  display: flex;
  align-items: center;
  justify-content: center;
  font-size: 18px;
  transition: all 0.2s;
  padding: 0;
}

.icon-img {
  width: 18px;
  height: 18px;
  object-fit: contain;
  display: block;
  opacity: 0.8;
  transition: opacity 0.2s;
}

.search-icon-btn:hover .icon-img,
.refresh-btn:hover .icon-img {
  opacity: 1;
}

.search-icon-btn:hover,
.refresh-btn:hover {
  background: rgba(0, 0, 0, 0.05);
  transition: background 0.2s;
  color: #666;
}

.back-btn:hover {
  background: rgba(0, 0, 0, 0.05);
}

.search-bar {
  padding: 12px;
  border-bottom: 1px solid rgba(0, 0, 0, 0.1);
  background: rgba(255, 255, 255, 0.9);
  backdrop-filter: blur(5px);
  display: flex;
  align-items: center;
  gap: 8px;
}

.search-input {
  flex: 1;
  padding: 8px 12px;
  border: 1px solid rgba(0, 0, 0, 0.1);
  border-radius: 6px;
  font-size: 14px;
  background: rgba(245, 245, 245, 0.9);
  backdrop-filter: blur(5px);
  transition: all 0.2s;
}

.search-input:focus {
  outline: none;
  background: rgba(255, 255, 255, 0.95);
  border-color: #00aaff;
  box-shadow: 0 0 0 2px rgba(0, 170, 255, 0.2);
}

.add-friend-icon {
  width: 32px;
  height: 32px;
  border: none;
  background: transparent;
  border-radius: 6px;
  cursor: pointer;
  font-size: 24px;
  color: #666;
  transition: all 0.2s;
  display: flex;
  align-items: center;
  justify-content: center;
}

.add-friend-icon:hover {
  background: #e8e8e8;
  transform: rotate(90deg);
}

.conversation-list {
  flex: 1;
  overflow-y: auto;
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(5px);
}

.loading-state,
.empty-state {
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  padding: 40px 20px;
  color: #999;
  gap: 12px;
}

.spinner {
  width: 32px;
  height: 32px;
  border: 3px solid #f3f3f3;
  border-top: 3px solid #00aaff;
  border-radius: 50%;
  animation: spin 1s linear infinite;
}

@keyframes spin {
  0% { transform: rotate(0deg); }
  100% { transform: rotate(360deg); }
}

.conversation-item {
  display: flex;
  align-items: center;
  padding: 12px 16px;
  cursor: pointer;
  transition: background 0.2s;
  border-bottom: 1px solid #f0f0f0;
  gap: 12px;
}

.conversation-item:hover {
  background: rgba(245, 245, 245, 0.8);
}

.conversation-item.active {
  background: rgba(232, 244, 253, 0.8);
}

.conversation-avatar {
  width: 48px;
  height: 48px;
  border-radius: 50%;
  background: linear-gradient(135deg, #ff6b9d 0%, #c44569 100%);
  color: white;
  display: flex;
  align-items: center;
  justify-content: center;
  font-size: 18px;
  font-weight: 600;
  flex-shrink: 0;
}

.conversation-info {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.conversation-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 8px;
}

.conversation-name {
  font-size: 15px;
  font-weight: 500;
  color: #333;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}

.conversation-time {
  font-size: 12px;
  color: #999;
  flex-shrink: 0;
}

.conversation-preview {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 8px;
}

.preview-text {
  font-size: 13px;
  color: #999;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  flex: 1;
}

.unread-badge {
  background: #ff3b30;
  color: white;
  font-size: 11px;
  font-weight: 600;
  padding: 2px 6px;
  border-radius: 10px;
  min-width: 18px;
  text-align: center;
  flex-shrink: 0;
}

.pending-requests {
  border-top: 1px solid #e0e0e0;
  background: #fafafa;
}

.pending-header {
  padding: 12px 16px;
  cursor: pointer;
  display: flex;
  justify-content: space-between;
  align-items: center;
  font-size: 13px;
  color: #666;
  font-weight: 500;
  transition: background 0.2s;
}

.pending-header:hover {
  background: #f0f0f0;
}

.toggle-icon {
  font-size: 10px;
  color: #999;
}

.pending-list {
  border-top: 1px solid #e0e0e0;
  background: white;
}

.pending-item {
  padding: 12px 16px;
  display: flex;
  justify-content: space-between;
  align-items: center;
  border-bottom: 1px solid #f0f0f0;
  font-size: 14px;
}

.pending-actions {
  display: flex;
  gap: 8px;
}

.accept-btn-small,
.reject-btn-small {
  padding: 4px 12px;
  border: none;
  border-radius: 4px;
  font-size: 12px;
  cursor: pointer;
  transition: all 0.2s;
}

.accept-btn-small {
  background: #34c759;
  color: white;
}

.accept-btn-small:hover {
  background: #30a14e;
}

.reject-btn-small {
  background: #ff9500;
  color: white;
}

.reject-btn-small:hover {
  background: #e6850e;
}


/* 对话框样式 */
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
  z-index: 1000;
}

.dialog-content {
  background: white;
  border-radius: 12px;
  width: 90%;
  max-width: 500px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.3);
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
}

.form-group {
  margin-bottom: 20px;
}

.form-group label {
  display: block;
  margin-bottom: 8px;
  color: #666;
  font-size: 14px;
  font-weight: 500;
}

.form-input {
  width: 100%;
  padding: 10px 12px;
  border: 1px solid #ddd;
  border-radius: 6px;
  font-size: 14px;
  color: #333;
  background: white;
  transition: border-color 0.3s;
  box-sizing: border-box;
}

.form-input:focus {
  outline: none;
  border-color: #2196f3;
  box-shadow: 0 0 0 2px rgba(33, 150, 243, 0.1);
}

.form-input:disabled {
  background: #f5f5f5;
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
  background: #4caf50;
  color: white;
}

.dialog-confirm-btn:hover:not(:disabled) {
  background: #45a049;
}

.dialog-cancel-btn:disabled,
.dialog-confirm-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}

/* 聊天对话框样式 */
/* 右侧：聊天窗口 */
.chat-window {
  flex: 1;
  display: flex;
  flex-direction: column;
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  height: 100%;
  overflow: hidden;
}

.chat-placeholder {
  flex: 1;
  display: flex;
  align-items: center;
  justify-content: center;
  background: linear-gradient(135deg, #f5f7fa 0%, #c3cfe2 100%);
}

.placeholder-content {
  text-align: center;
  color: #999;
}

.placeholder-icon {
  font-size: 64px;
  margin-bottom: 16px;
  opacity: 0.5;
}

.placeholder-content p {
  font-size: 16px;
  margin: 0;
}

.chat-container {
  display: flex;
  flex-direction: column;
  height: 100%;
}

.chat-header {
  height: 60px;
  background: #fafafa;
  border-bottom: 1px solid #e0e0e0;
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 0 20px;
}

.chat-header-info {
  display: flex;
  align-items: center;
  gap: 12px;
  flex: 1;
}

.chat-avatar-small {
  width: 40px;
  height: 40px;
  border-radius: 50%;
  background: linear-gradient(135deg, #ff6b9d 0%, #c44569 100%);
  color: white;
  display: flex;
  align-items: center;
  justify-content: center;
  font-size: 16px;
  font-weight: 600;
}

.chat-title h3 {
  margin: 0;
  font-size: 16px;
  font-weight: 500;
  color: #333;
}

.chat-header-actions {
  display: flex;
  gap: 8px;
}

.header-action-btn {
  width: 32px;
  height: 32px;
  border: none;
  background: transparent;
  border-radius: 6px;
  cursor: pointer;
  font-size: 16px;
  transition: background 0.2s;
}

.header-action-btn:hover {
  background: #e8e8e8;
}

.chat-content {
  flex: 1;
  overflow-y: auto;
  padding: 20px;
  background: #ececec;
  scroll-behavior: smooth;
}

.loading-older-messages {
  text-align: center;
  color: #999;
  padding: 12px;
  font-size: 12px;
  margin-bottom: 12px;
}

.loading-messages {
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  padding: 40px;
  gap: 12px;
  color: #999;
}

.empty-messages {
  text-align: center;
  color: #999;
  padding: 40px;
  font-size: 14px;
}

.messages-list {
  display: flex;
  flex-direction: column;
  gap: 12px;
}

.message-bubble {
  display: flex;
  align-items: flex-end;
  gap: 8px;
  max-width: 70%;
  animation: fadeIn 0.3s ease-in;
}

@keyframes fadeIn {
  from {
    opacity: 0;
    transform: translateY(10px);
  }
  to {
    opacity: 1;
    transform: translateY(0);
  }
}

.message-bubble.sent {
  align-self: flex-end;
  flex-direction: row-reverse;
}

.message-bubble.received {
  align-self: flex-start;
}

.message-content-wrapper {
  background: #ff6b9d;
  color: white;
  padding: 10px 14px;
  border-radius: 12px;
  border-bottom-right-radius: 4px;
  position: relative;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.1);
}

.message-bubble.received .message-content-wrapper {
  background: white;
  color: #333;
  border-bottom-right-radius: 12px;
  border-bottom-left-radius: 4px;
}

.message-text-content {
  word-wrap: break-word;
  font-size: 14px;
  line-height: 1.5;
  margin: 0;
}

.message-time-small {
  font-size: 11px;
  opacity: 0.7;
  margin-top: 4px;
  align-self: flex-end;
}

.invite-message-card {
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  color: white;
  padding: 16px;
  border-radius: 12px;
  border-bottom-right-radius: 4px;
  max-width: 100%;
  display: flex;
  flex-direction: column;
  gap: 12px;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.15);
}

.message-bubble.received .invite-message-card {
  background: white;
  color: #333;
  border-bottom-right-radius: 12px;
  border-bottom-left-radius: 4px;
}

.invite-icon-large {
  font-size: 32px;
  text-align: center;
}

.invite-info {
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.invite-title {
  font-size: 16px;
  font-weight: 600;
  margin: 0;
}

.invite-desc {
  font-size: 13px;
  opacity: 0.9;
  margin: 0;
}

.accept-invite-button {
  padding: 8px 16px;
  background: white;
  color: #667eea;
  border: none;
  border-radius: 6px;
  font-size: 13px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.2s;
  align-self: flex-start;
}

.accept-invite-button:hover {
  background: #f5f5f5;
  transform: translateY(-1px);
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
}

/* 聊天输入区域 */
.chat-input-area {
  border-top: 1px solid rgba(0, 0, 0, 0.1);
  background: rgba(255, 255, 255, 0.9);
  backdrop-filter: blur(5px);
  display: flex;
  flex-direction: column;
  min-height: 180px;
}

.input-toolbar {
  display: flex;
  gap: 6px;
  padding: 12px 20px;
  border-bottom: 1px solid rgba(0, 0, 0, 0.1);
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(5px);
}

.toolbar-btn {
  width: 36px;
  height: 36px;
  border: none;
  background: transparent;
  border-radius: 6px;
  cursor: pointer;
  font-size: 18px;
  transition: all 0.2s;
  color: #666;
  display: flex;
  align-items: center;
  justify-content: center;
}

.toolbar-btn:hover {
  background: #f0f0f0;
  transform: scale(1.1);
}

.input-wrapper {
  padding: 16px 20px;
}

.message-textarea {
  width: 100%;
  min-height: 100px;
  max-height: 200px;
  padding: 14px 16px;
  border: 1px solid rgba(0, 0, 0, 0.1);
  border-radius: 8px;
  font-size: 15px;
  font-family: inherit;
  line-height: 1.6;
  resize: vertical;
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(5px);
  transition: all 0.2s;
  box-sizing: border-box;
}

.message-textarea:focus {
  outline: none;
  border-color: #00aaff;
  box-shadow: 0 0 0 2px rgba(0, 170, 255, 0.1);
}

.message-textarea:disabled {
  background: #f5f5f5;
  cursor: not-allowed;
}

.send-area {
  padding: 12px 20px 16px;
  display: flex;
  justify-content: flex-end;
  background: white;
  border-top: 1px solid #f0f0f0;
}

.send-button {
  padding: 12px 32px;
  background: linear-gradient(135deg, #ff6b9d 0%, #c44569 100%);
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 15px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.2s;
  box-shadow: 0 2px 8px rgba(255, 107, 157, 0.3);
  min-width: 100px;
}

.send-button:hover:not(:disabled) {
  transform: translateY(-1px);
  box-shadow: 0 4px 12px rgba(255, 107, 157, 0.4);
}

.send-button:disabled {
  opacity: 0.5;
  cursor: not-allowed;
  transform: none;
  box-shadow: none;
}

/* 对话框样式 */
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
  z-index: 1000;
  backdrop-filter: blur(4px);
}

.dialog-content {
  background: white;
  border-radius: 12px;
  width: 90%;
  max-width: 500px;
  box-shadow: 0 8px 32px rgba(0, 0, 0, 0.3);
  animation: slideUp 0.3s ease-out;
}

@keyframes slideUp {
  from {
    opacity: 0;
    transform: translateY(20px);
  }
  to {
    opacity: 1;
    transform: translateY(0);
  }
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
  font-weight: 600;
}

.dialog-close-btn {
  background: none;
  border: none;
  font-size: 28px;
  color: #999;
  cursor: pointer;
  padding: 0;
  width: 32px;
  height: 32px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 50%;
  transition: all 0.2s;
}

.dialog-close-btn:hover {
  background: #f5f5f5;
  color: #333;
}

.dialog-body {
  padding: 20px;
  max-height: 60vh;
  overflow-y: auto;
}

.form-group {
  margin-bottom: 20px;
}

.form-group label {
  display: block;
  margin-bottom: 8px;
  color: #666;
  font-size: 14px;
  font-weight: 500;
}

.form-input {
  width: 100%;
  padding: 10px 12px;
  border: 1px solid #ddd;
  border-radius: 6px;
  font-size: 14px;
  color: #333;
  background: white;
  transition: border-color 0.2s;
  box-sizing: border-box;
}

.form-input:focus {
  outline: none;
  border-color: #00aaff;
  box-shadow: 0 0 0 2px rgba(0, 170, 255, 0.1);
}

.form-input:disabled {
  background: #f5f5f5;
  cursor: not-allowed;
}

.search-result {
  margin-top: 16px;
  padding-top: 16px;
  border-top: 1px solid #e0e0e0;
}

.user-card {
  display: flex;
  justify-content: space-between;
  align-items: center;
  padding: 16px;
  background: #f9f9f9;
  border-radius: 8px;
  gap: 16px;
}

.user-info h3 {
  margin: 0 0 8px 0;
  color: #333;
  font-size: 18px;
}

.user-info p {
  margin: 4px 0;
  color: #666;
  font-size: 14px;
}

.add-friend-btn {
  padding: 10px 20px;
  background: linear-gradient(135deg, #ff6b9d 0%, #c44569 100%);
  color: white;
  border: none;
  border-radius: 6px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.2s;
  white-space: nowrap;
}

.add-friend-btn:hover {
  transform: translateY(-1px);
  box-shadow: 0 4px 12px rgba(255, 107, 157, 0.3);
}

.dialog-footer {
  display: flex;
  justify-content: flex-end;
  gap: 12px;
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
  transition: all 0.2s;
}

.dialog-cancel-btn {
  background: #f5f5f5;
  color: #333;
}

.dialog-cancel-btn:hover:not(:disabled) {
  background: #e0e0e0;
}

.dialog-confirm-btn {
  background: linear-gradient(135deg, #00aaff 0%, #0088cc 100%);
  color: white;
}

.dialog-confirm-btn:hover:not(:disabled) {
  transform: translateY(-1px);
  box-shadow: 0 4px 12px rgba(0, 170, 255, 0.3);
}

.dialog-cancel-btn:disabled,
.dialog-confirm-btn:disabled {
  opacity: 0.5;
  cursor: not-allowed;
  transform: none;
}

/* 响应式设计 */
@media (max-width: 768px) {
  .conversation-sidebar {
    width: 100%;
    max-width: 100%;
  }
  
  .main-container {
    flex-direction: column;
  }
  
  .chat-window {
    height: calc(100vh - 360px);
  }
}
</style>

