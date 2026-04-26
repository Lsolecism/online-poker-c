<script setup>
import { ref, onMounted, onBeforeUnmount, computed } from 'vue'
import { getRoomList, createRoom, createTestRoom, searchRoomByName, getProfile } from '../utils/api.js'

// 导入图标
import searchIcon from '../assets/icon/搜索.png'
import refreshIcon from '../assets/icon/刷新.png'
import roomIcon from '../assets/icon/房间.png'
import backImg from '../assets/bgImg/back.jpg'

const emit = defineEmits(['back-to-home', 'token-expired', 'enter-room'])

// 状态管理
const rooms = ref([])
const loading = ref(false)
const error = ref(null)
const currentPage = ref(1)
const roomCount = ref(0)  // 当前页的房间数量
const hasNextPage = ref(false)  // 是否有下一页
const searchKeyword = ref('')
const searching = ref(false)
const isSearchMode = ref(false)  // 是否处于搜索模式
const showCreateDialog = ref(false)
const creatingRoom = ref(false)
const creatingTestRoom = ref(false)
const roomName = ref('')
const isPrivate = ref(false)
const userInfo = ref(null)
const refreshTimer = ref(null)
const pageInput = ref('')  // 页码输入框的值
const REFRESH_INTERVAL = 5000  // 5秒刷新一次房间列表
const PAGE_SIZE = 20  // 每页20个房间（与后端一致）

// 加载用户信息
const loadUserInfo = async () => {
  try {
    const data = await getProfile()
    userInfo.value = data
  } catch (err) {
    console.error('获取用户信息失败:', err)
    if (err.status === 401) {
      emit('token-expired')
    }
  }
}

// 加载房间列表（支持分页）
const loadRoomList = async (page = currentPage.value, silent = false) => {
  // 如果 page 是事件对象，使用默认值
  if (page && typeof page !== 'number' && typeof page !== 'string') {
    page = currentPage.value
  }
  
  // 确保 page 是数字
  page = typeof page === 'string' ? parseInt(page) : page
  if (isNaN(page) || page < 1) {
    page = currentPage.value
  }
  
  if (!silent) {
    loading.value = true
  }
  error.value = null
  try {
    const data = await getRoomList(page)
    const roomsList = data.rooms || []
    rooms.value = roomsList
    roomCount.value = roomsList.length
    
    // 判断是否有下一页：如果返回的房间数等于PAGE_SIZE，可能还有下一页
    // 如果少于PAGE_SIZE，肯定是最后一页
    hasNextPage.value = roomsList.length === PAGE_SIZE
    
    // 如果当前页没有房间且不是第1页，返回第1页
    if (roomsList.length === 0 && page > 1) {
      currentPage.value = 1
      await loadRoomList(1, silent)
      return
    }
    
    currentPage.value = page
  } catch (err) {
    console.error('获取房间列表失败:', err)
    if (err.status === 401) {
      error.value = '登录已过期，请重新登录'
      setTimeout(() => {
        emit('token-expired')
      }, 1500)
    } else {
      if (!silent) {
        error.value = err.data?.message || err.message || '获取房间列表失败'
      }
    }
  } finally {
    if (!silent) {
      loading.value = false
    }
  }
}

// 检查并更新房间列表（增量更新，避免闪烁）
const checkAndUpdateRooms = async () => {
  try {
    const data = await getRoomList(currentPage.value)
    const newRooms = data.rooms || []
    
    if (newRooms.length === 0 && rooms.value.length === 0) {
      return // 都没有房间，无需更新
    }
    
    // 创建房间ID到房间对象的映射
    const newRoomsMap = new Map()
    newRooms.forEach(room => {
      newRoomsMap.set(room.room_id, room)
    })
    
    const currentRoomsMap = new Map()
    rooms.value.forEach(room => {
      currentRoomsMap.set(room.room_id, room)
    })
    
    // 检查是否有变化（新增、删除或更新）
    let hasChanges = false
    
    // 检查新增或更新的房间
    for (const newRoom of newRooms) {
      const currentRoom = currentRoomsMap.get(newRoom.room_id)
      if (!currentRoom) {
        // 新增的房间
        hasChanges = true
        break
      }
      // 检查房间信息是否有变化（比较关键字段）
      if (currentRoom.player_count !== newRoom.player_count ||
          currentRoom.is_full !== newRoom.is_full ||
          currentRoom.is_started !== newRoom.is_started ||
          currentRoom.name !== newRoom.name) {
        hasChanges = true
        break
      }
    }
    
    // 检查是否有删除的房间
    if (!hasChanges && newRooms.length !== rooms.value.length) {
      hasChanges = true
    }
    
    // 只在有变化时才更新，避免不必要的重新渲染
    if (hasChanges) {
      rooms.value = newRooms
      roomCount.value = newRooms.length
      hasNextPage.value = newRooms.length === PAGE_SIZE
    }
  } catch (err) {
    console.error('检查房间列表失败:', err)
    // 静默失败，不显示错误（避免干扰用户）
  }
}

// 搜索房间
const handleSearch = async () => {
  if (!searchKeyword.value.trim()) {
    // 如果搜索关键词为空，重置到第1页并重新加载房间列表
    isSearchMode.value = false
    currentPage.value = 1
    await loadRoomList(1)
    return
  }

  searching.value = true
  isSearchMode.value = true
  error.value = null
  try {
    const data = await searchRoomByName(searchKeyword.value.trim())
    rooms.value = data.rooms || []
    roomCount.value = rooms.value.length
    hasNextPage.value = false  // 搜索结果不支持分页
    currentPage.value = 1
  } catch (err) {
    console.error('搜索房间失败:', err)
    if (err.status === 401) {
      error.value = '登录已过期，请重新登录'
      setTimeout(() => {
        emit('token-expired')
      }, 1500)
    } else {
      error.value = err.data?.message || err.message || '搜索房间失败'
    }
  } finally {
    searching.value = false
  }
}

// 清除搜索
const clearSearch = async () => {
  searchKeyword.value = ''
  isSearchMode.value = false
  currentPage.value = 1
  await loadRoomList(1)
}

// 上一页
const goToPreviousPage = async () => {
  if (currentPage.value > 1) {
    await loadRoomList(currentPage.value - 1)
    // 滚动到顶部
    window.scrollTo({ top: 0, behavior: 'smooth' })
  }
}

// 下一页
const goToNextPage = async () => {
  if (hasNextPage.value) {
    await loadRoomList(currentPage.value + 1)
    // 滚动到顶部
    window.scrollTo({ top: 0, behavior: 'smooth' })
  }
}

// 跳转到指定页
const goToPage = async (page) => {
  const targetPage = parseInt(page)
  if (targetPage !== currentPage.value && targetPage >= 1) {
    await loadRoomList(targetPage)
    // 滚动到顶部
    window.scrollTo({ top: 0, behavior: 'smooth' })
  }
}

// 跳转到输入的页码
const goToInputPage = async (event) => {
  // 如果是键盘事件，阻止默认行为
  if (event && event.preventDefault) {
    event.preventDefault()
  }
  const page = parseInt(pageInput.value)
  if (page && page >= 1) {
    pageInput.value = ''
    await goToPage(page)
  }
}

// 打开创建房间对话框
const openCreateDialog = () => {
  roomName.value = ''
  isPrivate.value = false
  showCreateDialog.value = true
}

// 关闭创建房间对话框
const closeCreateDialog = () => {
  showCreateDialog.value = false
  roomName.value = ''
  isPrivate.value = false
}

// 创建房间
const handleCreateRoom = async () => {
  if (!roomName.value.trim()) {
    alert('请输入房间名称')
    return
  }

  creatingRoom.value = true
  try {
    const data = await createRoom(roomName.value.trim(), isPrivate.value)
    const roomId = data.room_id || data.room?.room_id
    if (roomId) {
      closeCreateDialog()
      // 跳转到房间页面
      emit('enter-room', roomId)
    } else {
      alert('房间创建成功！')
      closeCreateDialog()
      // 重新加载房间列表（回到第1页）
      currentPage.value = 1
      await loadRoomList(1)
    }
  } catch (err) {
    console.error('创建房间失败:', err)
    alert(err.data?.message || err.message || '创建房间失败')
  } finally {
    creatingRoom.value = false
  }
}

// 创建测试房间
const handleCreateTestRoom = async () => {
  if (!confirm('确定要创建测试房间吗？测试房间将使用固定的测试牌，但仍需要3个玩家才能开始游戏。')) {
    return
  }

  creatingTestRoom.value = true
  try {
    const data = await createTestRoom()
    const roomId = data.room_id || data.room?.room_id
    if (roomId) {
      // 跳转到房间页面
      emit('enter-room', roomId)
    } else {
      alert('测试房间创建成功！')
      // 重新加载房间列表（回到第1页）
      currentPage.value = 1
      await loadRoomList(1)
    }
  } catch (err) {
    console.error('创建测试房间失败:', err)
    alert(err.data?.message || err.message || '创建测试房间失败')
  } finally {
    creatingTestRoom.value = false
  }
}

// 格式化时间
const formatTime = (timestamp) => {
  if (!timestamp) return ''
  const date = new Date(timestamp * 1000)
  return date.toLocaleString('zh-CN')
}

// 启动自动刷新
const startAutoRefresh = () => {
  if (refreshTimer.value) {
    clearInterval(refreshTimer.value)
  }
  refreshTimer.value = setInterval(async () => {
    if (!isSearchMode.value) {
      // 只有在没有搜索关键词时才自动刷新
      // 使用增量更新，避免闪烁
      await checkAndUpdateRooms()
    }
  }, REFRESH_INTERVAL)
}

// 停止自动刷新
const stopAutoRefresh = () => {
  if (refreshTimer.value) {
    clearInterval(refreshTimer.value)
    refreshTimer.value = null
  }
}

onMounted(async () => {
  await loadUserInfo()
  await loadRoomList()
  startAutoRefresh()
  console.log('LobbyPage: 已启动房间列表轮询')
})

onBeforeUnmount(() => {
  stopAutoRefresh()
  console.log('LobbyPage: 已停止房间列表轮询')
})
</script>

<template>
  <div class="lobby-container" :style="{ backgroundImage: `url(${backImg})` }">
    <div class="lobby-content">
      <!-- 错误提示 -->
      <div v-if="error" class="error-card">
        <p class="error-text">{{ error }}</p>
        <button @click="error = null" class="close-btn">×</button>
      </div>

      <!-- 搜索和创建区域 -->
      <div class="action-section">
        <div class="search-box">
          <div class="search-input-wrapper">
            <input
              v-model="searchKeyword"
              type="text"
              class="search-input"
              placeholder="搜索房间名称..."
              @keyup.enter="handleSearch"
            />
            <button 
              v-if="searchKeyword.trim()" 
              @click="clearSearch" 
              class="search-clear-btn"
            >
              ✕
            </button>
          </div>
          <button @click="handleSearch" class="search-btn" :disabled="searching || loading">
            <template v-if="!searching">
              <img :src="searchIcon" alt="搜索" class="btn-icon-img" />
              搜索
            </template>
            <span v-else>搜索中...</span>
          </button>
          <button @click="() => loadRoomList()" class="refresh-btn" :disabled="loading || searching">
            <img :src="refreshIcon" alt="刷新" class="btn-icon-img" :class="{ 'spinning': loading }" />
            <span>{{ loading ? '刷新中...' : '刷新' }}</span>
          </button>
        </div>
        <div class="action-buttons">
          <button @click="openCreateDialog" class="create-btn">
            ➕ 创建房间
          </button>
          <button @click="handleCreateTestRoom" class="create-btn test-btn" :disabled="creatingTestRoom || creatingRoom">
            <span v-if="!creatingTestRoom">🧪 创建测试房间</span>
            <span v-else>创建中...</span>
          </button>
        </div>
      </div>

      <!-- 房间列表 -->
      <div class="rooms-section">
        <div class="section-header">
          <h2>
            <img :src="roomIcon" alt="房间" class="section-icon" />
            <span>{{ isSearchMode ? '搜索结果' : '房间列表' }}</span>
            <span class="room-count-badge">{{ rooms.length }}</span>
          </h2>
          <div v-if="isSearchMode" class="search-mode-indicator">
            <span>搜索模式</span>
            <button @click="clearSearch" class="clear-search-btn">清除搜索</button>
          </div>
        </div>
        
        <!-- 加载状态 -->
        <div v-if="loading" class="loading-card">
          <div class="spinner"></div>
          <p>加载中...</p>
        </div>
        
        <!-- 空状态 -->
        <div v-else-if="rooms.length === 0" class="empty-card">
          <div class="empty-icon">🔍</div>
          <p>{{ isSearchMode ? '没有找到匹配的房间' : '暂无房间，快来创建一个吧！' }}</p>
        </div>
        
        <!-- 房间网格 -->
        <div v-else class="rooms-grid">
          <div 
            v-for="room in rooms" 
            :key="room.room_id" 
            class="room-card"
            :class="{ 'room-full': room.is_full, 'room-started': room.is_started }"
          >
            <div class="room-card-header">
              <div class="room-title-section">
                <h3 class="room-name">{{ room.name }}</h3>
                <span :class="['room-status', room.is_private ? 'private' : 'public']">
                  {{ room.is_private ? '🔒 私人' : '🌐 公开' }}
                </span>
              </div>
            </div>
            
            <div class="room-info">
              <div class="info-row">
                <span class="info-label">房间ID</span>
                <span class="info-value">#{{ room.room_id }}</span>
              </div>
              <div class="info-row">
                <span class="info-label">玩家数</span>
                <span class="info-value">
                  <span class="player-count">{{ room.player_count }}</span>
                  <span class="player-separator">/</span>
                  <span class="player-max">3</span>
                </span>
              </div>
              <div class="info-row">
                <span class="info-label">状态</span>
                <span :class="['status-badge', room.is_full ? 'full' : room.is_started ? 'started' : 'waiting']">
                  {{ room.is_full ? '已满员' : room.is_started ? '游戏中' : '等待中' }}
                </span>
              </div>
              <div class="info-row">
                <span class="info-label">创建时间</span>
                <span class="info-value time-value">{{ formatTime(room.created_at) }}</span>
              </div>
            </div>
            
            <div class="room-actions">
              <button 
                class="join-btn" 
                :class="{ 'disabled': room.is_full || room.is_started }"
                :disabled="room.is_full || room.is_started"
                @click="() => emit('enter-room', room.room_id)"
              >
                <span v-if="room.is_full">🚫 已满员</span>
                <span v-else-if="room.is_started">🎮 游戏中</span>
                <span v-else>✨ 加入房间</span>
              </button>
            </div>
          </div>
        </div>
        
        <!-- 分页组件 -->
        <div v-if="!isSearchMode && rooms.length > 0" class="pagination-container">
          <div class="pagination">
            <button 
              class="pagination-btn prev-btn" 
              :disabled="currentPage <= 1 || loading"
              @click="goToPreviousPage"
            >
              ← 上一页
            </button>
            
            <div class="pagination-info">
              <span class="page-info-text">
                第 <strong>{{ currentPage }}</strong> 页
              </span>
              <span class="page-separator">|</span>
              <span class="page-info-text">
                共 <strong>{{ roomCount }}</strong> 个房间
              </span>
            </div>
            
            <div class="pagination-jump">
              <input
                v-model="pageInput"
                type="number"
                min="1"
                placeholder="页码"
                class="page-input"
                @keyup.enter="goToInputPage"
              />
              <button 
                class="jump-btn"
                @click="goToInputPage"
                :disabled="!pageInput || loading"
              >
                跳转
              </button>
            </div>
            
            <button 
              class="pagination-btn next-btn" 
              :disabled="!hasNextPage || loading"
              @click="goToNextPage"
            >
              下一页 →
            </button>
          </div>
        </div>
      </div>
    </div>

    <!-- 创建房间对话框 -->
    <div v-if="showCreateDialog" class="dialog-overlay" @click.self="closeCreateDialog">
      <div class="dialog-content">
        <div class="dialog-header">
          <h2>创建房间</h2>
          <button @click="closeCreateDialog" class="dialog-close-btn">×</button>
        </div>
        <div class="dialog-body">
          <div class="form-group">
            <label>房间名称：</label>
            <input
              v-model="roomName"
              type="text"
              class="form-input"
              placeholder="请输入房间名称（最多63个字符）"
              maxlength="63"
              :disabled="creatingRoom"
            />
          </div>
          <div class="form-group">
            <label>
              <input
                v-model="isPrivate"
                type="checkbox"
                :disabled="creatingRoom"
              />
              私人房间
            </label>
          </div>
        </div>
        <div class="dialog-footer">
          <button @click="closeCreateDialog" class="dialog-cancel-btn" :disabled="creatingRoom">取消</button>
          <button @click="handleCreateRoom" class="dialog-confirm-btn" :disabled="creatingRoom || !roomName.trim()">
            {{ creatingRoom ? '创建中...' : '创建' }}
          </button>
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
.lobby-container {
  min-height: 100vh;
  background-size: cover;
  background-position: center;
  background-repeat: no-repeat;
  background-attachment: fixed;
  padding: 20px;
  padding-top: 100px;
  position: relative;
}

.lobby-container::before {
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

.lobby-content {
  max-width: 1400px;
  margin: 0 auto;
  position: relative;
  z-index: 1;
}

.error-card {
  background: linear-gradient(135deg, #ff6b6b 0%, #ee5a6f 100%);
  color: white;
  border-radius: 12px;
  padding: 16px 20px;
  margin-bottom: 24px;
  display: flex;
  justify-content: space-between;
  align-items: center;
  box-shadow: 0 4px 15px rgba(238, 90, 111, 0.3);
  animation: slideDown 0.3s ease-out;
}

.error-text {
  color: white;
  margin: 0;
  font-weight: 500;
  flex: 1;
}

.close-btn {
  background: rgba(255, 255, 255, 0.2);
  border: none;
  font-size: 20px;
  color: white;
  cursor: pointer;
  padding: 0;
  width: 28px;
  height: 28px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 50%;
  transition: all 0.2s;
  margin-left: 12px;
}

.close-btn:hover {
  background: rgba(255, 255, 255, 0.3);
  transform: rotate(90deg);
}

.action-section {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 16px;
  box-shadow: 0 8px 32px rgba(0, 0, 0, 0.1);
  padding: 24px 32px;
  margin-bottom: 24px;
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 24px;
  border: 1px solid rgba(255, 255, 255, 0.2);
  transition: transform 0.2s, box-shadow 0.2s;
}

.action-section:hover {
  transform: translateY(-2px);
  box-shadow: 0 12px 40px rgba(0, 0, 0, 0.15);
}

.search-box {
  display: flex;
  gap: 12px;
  flex: 1;
  align-items: center;
}

.search-input-wrapper {
  position: relative;
  flex: 1;
  display: flex;
  align-items: center;
}

.search-input {
  width: 100%;
  padding: 14px 40px 14px 16px;
  border: 2px solid #e0e0e0;
  border-radius: 12px;
  font-size: 15px;
  transition: all 0.3s;
  background: white;
}

.search-input:focus {
  outline: none;
  border-color: #667eea;
  box-shadow: 0 0 0 4px rgba(102, 126, 234, 0.1);
  transform: translateY(-1px);
}

.search-clear-btn {
  position: absolute;
  right: 8px;
  background: #f5f5f5;
  border: none;
  width: 24px;
  height: 24px;
  border-radius: 50%;
  cursor: pointer;
  display: flex;
  align-items: center;
  justify-content: center;
  color: #666;
  font-size: 14px;
  transition: all 0.2s;
}

.search-clear-btn:hover {
  background: #e0e0e0;
  color: #333;
  transform: scale(1.1);
}

.search-btn,
.refresh-btn {
  padding: 14px 24px;
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  color: white;
  border: none;
  border-radius: 12px;
  font-size: 15px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  white-space: nowrap;
  box-shadow: 0 4px 15px rgba(102, 126, 234, 0.3);
  display: flex;
  align-items: center;
  gap: 8px;
}

.search-btn:hover:not(:disabled),
.refresh-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(102, 126, 234, 0.4);
}

.search-btn:active:not(:disabled),
.refresh-btn:active:not(:disabled) {
  transform: translateY(0);
}

.search-btn:disabled,
.refresh-btn:disabled {
  opacity: 0.5;
  cursor: not-allowed;
  transform: none;
}

.refresh-btn {
  background: linear-gradient(135deg, #11998e 0%, #38ef7d 100%);
  box-shadow: 0 4px 15px rgba(17, 153, 142, 0.3);
}

.refresh-btn:hover:not(:disabled) {
  box-shadow: 0 6px 20px rgba(17, 153, 142, 0.4);
}

.action-buttons {
  display: flex;
  gap: 12px;
}

.create-btn {
  padding: 14px 28px;
  background: linear-gradient(135deg, #ff6b6b 0%, #ee5a6f 100%);
  color: white;
  border: none;
  border-radius: 12px;
  font-size: 15px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  white-space: nowrap;
  box-shadow: 0 4px 15px rgba(255, 107, 107, 0.3);
}

.create-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(255, 107, 107, 0.4);
}

.create-btn:disabled {
  background: #ccc;
  cursor: not-allowed;
  transform: none;
  box-shadow: none;
}

.test-btn {
  background: linear-gradient(135deg, #9c27b0 0%, #e91e63 100%);
  box-shadow: 0 4px 15px rgba(156, 39, 176, 0.3);
}

.test-btn:hover:not(:disabled) {
  box-shadow: 0 6px 20px rgba(156, 39, 176, 0.4);
}

.rooms-section {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 16px;
  box-shadow: 0 8px 32px rgba(0, 0, 0, 0.1);
  padding: 32px;
  border: 1px solid rgba(255, 255, 255, 0.2);
}

.section-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  margin-bottom: 24px;
  padding-bottom: 16px;
  border-bottom: 2px solid #f0f0f0;
}

.section-header h2 {
  color: #333;
  font-size: 26px;
  margin: 0;
  display: flex;
  align-items: center;
  gap: 12px;
  font-weight: 700;
}

.section-icon {
  width: 28px;
  height: 28px;
  object-fit: contain;
  filter: drop-shadow(0 2px 4px rgba(0, 0, 0, 0.1));
}

.btn-icon-img {
  width: 18px;
  height: 18px;
  object-fit: contain;
  transition: transform 0.3s, opacity 0.3s;
  flex-shrink: 0;
  display: block;
  opacity: 0.9;
}

.search-btn:hover:not(:disabled) .btn-icon-img,
.refresh-btn:hover:not(:disabled) .btn-icon-img {
  opacity: 1;
}

.search-btn:hover:not(:disabled) .btn-icon-img,
.refresh-btn:hover:not(:disabled) .btn-icon-img:not(.spinning) {
  transform: scale(1.1);
}

.refresh-btn .btn-icon-img.spinning {
  animation: rotate 1s linear infinite;
  transform-origin: center;
}

@keyframes rotate {
  from { transform: rotate(0deg); }
  to { transform: rotate(360deg); }
}

.room-count-badge {
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  color: white;
  padding: 4px 12px;
  border-radius: 20px;
  font-size: 14px;
  font-weight: 600;
  margin-left: 8px;
}

.search-mode-indicator {
  display: flex;
  align-items: center;
  gap: 12px;
  color: #666;
  font-size: 14px;
}

.clear-search-btn {
  padding: 6px 16px;
  background: #f5f5f5;
  border: 1px solid #ddd;
  border-radius: 8px;
  font-size: 13px;
  cursor: pointer;
  transition: all 0.2s;
}

.clear-search-btn:hover {
  background: #e0e0e0;
  border-color: #bbb;
}

.loading-card,
.empty-card {
  text-align: center;
  padding: 60px 40px;
  color: #666;
}

.loading-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 16px;
}

.spinner {
  width: 40px;
  height: 40px;
  border: 4px solid #f3f3f3;
  border-top: 4px solid #667eea;
  border-radius: 50%;
  animation: spin 1s linear infinite;
}

.empty-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 16px;
}

.empty-icon {
  font-size: 64px;
  opacity: 0.5;
}

.empty-card p {
  font-size: 16px;
  color: #999;
  margin: 0;
}

.rooms-grid {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(360px, 1fr));
  gap: 24px;
}

.room-card {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 16px;
  padding: 24px;
  display: flex;
  flex-direction: column;
  gap: 18px;
  transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1);
  border: 2px solid transparent;
  box-shadow: 0 4px 15px rgba(0, 0, 0, 0.2);
  position: relative;
  overflow: hidden;
}

.room-card::before {
  content: '';
  position: absolute;
  top: 0;
  left: 0;
  right: 0;
  height: 4px;
  background: linear-gradient(90deg, #667eea 0%, #764ba2 100%);
  transform: scaleX(0);
  transition: transform 0.3s;
}

.room-card:hover {
  transform: translateY(-4px) scale(1.02);
  box-shadow: 0 12px 30px rgba(0, 0, 0, 0.15);
  border-color: #667eea;
}

.room-card:hover::before {
  transform: scaleX(1);
}

.room-card.room-full {
  opacity: 0.7;
}

.room-card.room-started {
  border-color: #4caf50;
}

.room-card.room-started::before {
  background: linear-gradient(90deg, #4caf50 0%, #45a049 100%);
}

.room-card-header {
  margin-bottom: 4px;
}

.room-title-section {
  display: flex;
  justify-content: space-between;
  align-items: flex-start;
  gap: 12px;
}

.room-name {
  margin: 0;
  color: #333;
  font-size: 20px;
  font-weight: 700;
  flex: 1;
  line-height: 1.3;
  word-break: break-word;
}

.room-status {
  padding: 6px 14px;
  border-radius: 20px;
  font-size: 12px;
  font-weight: 600;
  white-space: nowrap;
  flex-shrink: 0;
}

.room-status.public {
  background: linear-gradient(135deg, #e3f2fd 0%, #bbdefb 100%);
  color: #1976d2;
  box-shadow: 0 2px 8px rgba(25, 118, 210, 0.2);
}

.room-status.private {
  background: linear-gradient(135deg, #fce4ec 0%, #f8bbd0 100%);
  color: #c2185b;
  box-shadow: 0 2px 8px rgba(194, 24, 91, 0.2);
}

.room-info {
  display: flex;
  flex-direction: column;
  gap: 12px;
  padding: 16px;
  background: rgba(255, 255, 255, 0.7);
  border-radius: 12px;
  border: 1px solid #f0f0f0;
}

.info-row {
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 12px;
}

.info-label {
  color: #999;
  font-size: 13px;
  font-weight: 500;
  min-width: 80px;
}

.info-value {
  color: #333;
  font-size: 14px;
  font-weight: 600;
  text-align: right;
  flex: 1;
}

.player-count {
  color: #667eea;
  font-size: 16px;
  font-weight: 700;
}

.player-separator {
  margin: 0 4px;
  color: #999;
}

.player-max {
  color: #666;
}

.status-badge {
  padding: 4px 12px;
  border-radius: 12px;
  font-size: 12px;
  font-weight: 600;
}

.status-badge.waiting {
  background: linear-gradient(135deg, #fff3cd 0%, #ffe69c 100%);
  color: #856404;
}

.status-badge.full {
  background: linear-gradient(135deg, #f8d7da 0%, #f5c2c7 100%);
  color: #721c24;
}

.status-badge.started {
  background: linear-gradient(135deg, #d1e7dd 0%, #a3cfbb 100%);
  color: #0f5132;
}

.time-value {
  font-size: 12px;
  color: #999;
  font-weight: 500;
}

.room-actions {
  margin-top: auto;
  padding-top: 8px;
}

.join-btn {
  width: 100%;
  padding: 14px 24px;
  background: linear-gradient(135deg, #4caf50 0%, #45a049 100%);
  color: white;
  border: none;
  border-radius: 12px;
  font-size: 15px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 4px 15px rgba(76, 175, 80, 0.3);
}

.join-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(76, 175, 80, 0.4);
}

.join-btn:active:not(:disabled) {
  transform: translateY(0);
}

.join-btn.disabled,
.join-btn:disabled {
  background: linear-gradient(135deg, #ccc 0%, #bbb 100%);
  cursor: not-allowed;
  transform: none;
  box-shadow: none;
  opacity: 0.6;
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
  background: rgba(255, 255, 255, 0.98);
  backdrop-filter: blur(15px);
  border-radius: 12px;
  width: 90%;
  max-width: 500px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.4);
  position: relative;
  z-index: 1001;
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

/* 分页组件样式 */
.pagination-container {
  margin-top: 32px;
  padding-top: 24px;
  border-top: 2px solid #f0f0f0;
}

.pagination {
  display: flex;
  justify-content: center;
  align-items: center;
  gap: 16px;
  flex-wrap: wrap;
}

.pagination-btn {
  padding: 12px 24px;
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  color: white;
  border: none;
  border-radius: 12px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 4px 15px rgba(102, 126, 234, 0.3);
  white-space: nowrap;
}

.pagination-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(102, 126, 234, 0.4);
}

.pagination-btn:disabled {
  opacity: 0.5;
  cursor: not-allowed;
  transform: none;
  box-shadow: none;
}

.pagination-info {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 0 16px;
  color: #666;
  font-size: 14px;
}

.page-info-text {
  white-space: nowrap;
}

.page-info-text strong {
  color: #667eea;
  font-weight: 700;
  font-size: 16px;
}

.page-separator {
  color: #ddd;
}

.pagination-jump {
  display: flex;
  align-items: center;
  gap: 8px;
}

.page-input {
  width: 80px;
  padding: 10px 12px;
  border: 2px solid #e0e0e0;
  border-radius: 8px;
  font-size: 14px;
  text-align: center;
  transition: all 0.2s;
}

.page-input:focus {
  outline: none;
  border-color: #667eea;
  box-shadow: 0 0 0 3px rgba(102, 126, 234, 0.1);
}

.jump-btn {
  padding: 10px 20px;
  background: linear-gradient(135deg, #ff9800 0%, #f57c00 100%);
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.2s;
  white-space: nowrap;
}

.jump-btn:hover:not(:disabled) {
  transform: translateY(-1px);
  box-shadow: 0 4px 12px rgba(255, 152, 0, 0.3);
}

.jump-btn:disabled {
  opacity: 0.5;
  cursor: not-allowed;
  transform: none;
}

/* 动画 */
@keyframes slideDown {
  from {
    opacity: 0;
    transform: translateY(-20px);
  }
  to {
    opacity: 1;
    transform: translateY(0);
  }
}

@keyframes spin {
  0% { transform: rotate(0deg); }
  100% { transform: rotate(360deg); }
}

/* 响应式设计 */
@media (max-width: 768px) {
  .action-section {
    flex-direction: column;
    gap: 16px;
  }
  
  .search-box {
    width: 100%;
  }
  
  .action-buttons {
    width: 100%;
    flex-direction: column;
  }
  
  .action-buttons .create-btn {
    width: 100%;
  }
  
  .rooms-grid {
    grid-template-columns: 1fr;
  }
  
  .pagination {
    flex-direction: column;
    gap: 12px;
  }
  
  .pagination-info {
    padding: 0;
  }
  
  .section-header {
    flex-direction: column;
    align-items: flex-start;
    gap: 12px;
  }
}

@media (max-width: 480px) {
  .lobby-container {
    padding: 12px;
    padding-top: 100px;
  }
  
  .action-section {
    padding: 20px;
  }
  
  .rooms-section {
    padding: 20px;
  }
}
</style>

