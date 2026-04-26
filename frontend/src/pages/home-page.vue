<script setup>
import { ref, onMounted } from 'vue'
import { tokenManager, logout, getProfile } from '../utils/api.js'

const emit = defineEmits(['show-profile', 'show-friend', 'show-lobby'])

const userInfo = ref(null)
const loading = ref(false)
const error = ref(null)
const profileLoading = ref(false)

// 加载用户信息
const loadUserInfo = async () => {
  profileLoading.value = true
  try {
    const data = await getProfile()
    userInfo.value = data
  } catch (err) {
    console.error('获取用户信息失败:', err)
    error.value = err.data?.message || err.message || '获取用户信息失败'
  } finally {
    profileLoading.value = false
  }
}

onMounted(async () => {
  // 检查是否已登录
  if (!tokenManager.hasToken()) {
    // 如果没有 token，跳转到登录页
    window.location.reload()
    return
  }
  
  // 加载用户信息
  await loadUserInfo()
})

const handleLogout = async () => {
  loading.value = true
  error.value = null
  
  try {
    await logout()
    // 登出成功，跳转到登录页
    window.location.reload()
  } catch (err) {
    error.value = err.data?.message || err.message || '登出失败'
    console.error('登出失败:', err)
    // 即使失败也清除本地 token 并跳转
    setTimeout(() => {
      window.location.reload()
    }, 2000)
  } finally {
    loading.value = false
  }
}

const handleShowProfile = () => {
  emit('show-profile')
}

const handleShowFriend = () => {
  emit('show-friend')
}

const handleShowLobby = () => {
  emit('show-lobby')
}
</script>

<template>
  <div class="home-container">
    <div class="home-header">
      <h1>欢迎来到扑克游戏</h1>
      <div class="user-info-bar">
        <div v-if="profileLoading" class="loading-text">加载中...</div>
        <template v-else-if="userInfo">
          <span class="user-name">{{ userInfo.name || '未设置' }}</span>
          <span class="user-money">
            <span class="money-icon">💰</span>
            {{ userInfo.money || '0' }}
          </span>
          <button @click="handleShowProfile" class="profile-btn">个人中心</button>
          <button @click="handleShowFriend" class="friend-btn">好友管理</button>
          <button @click="handleShowLobby" class="lobby-btn">游戏大厅</button>
        </template>
        <button @click="handleLogout" class="logout-btn" :disabled="loading">
          {{ loading ? '登出中...' : '登出' }}
        </button>
      </div>
    </div>
    
    <div class="home-content">
      <div class="welcome-card">
        <h2>欢迎回来！</h2>
        <p>您已成功登录</p>
        <p class="token-info">Token 已保存，API 请求将自动携带认证信息</p>
        
        <div v-if="error" class="error-message">
          {{ error }}
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
.home-container {
  min-height: 100vh;
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  padding: 20px;
}

.home-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
  max-width: 1200px;
  margin: 0 auto;
  padding: 20px;
  background: white;
  border-radius: 12px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.1);
  margin-bottom: 20px;
}

.home-header h1 {
  color: #333;
  font-size: 28px;
}

.user-info-bar {
  display: flex;
  align-items: center;
  gap: 15px;
}

.loading-text {
  color: #666;
  font-size: 14px;
}

.user-name {
  color: #333;
  font-size: 16px;
  font-weight: 500;
  padding: 8px 12px;
  background: #f5f5f5;
  border-radius: 6px;
}

.user-money {
  display: flex;
  align-items: center;
  gap: 5px;
  color: #ff9800;
  font-size: 16px;
  font-weight: 600;
  padding: 8px 12px;
  background: #fff3e0;
  border-radius: 6px;
}

.money-icon {
  font-size: 18px;
}

.profile-btn {
  padding: 8px 16px;
  background: #2196f3;
  color: white;
  border: none;
  border-radius: 6px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: background 0.3s;
}

.profile-btn:hover {
  background: #1976d2;
}

.friend-btn {
  padding: 8px 16px;
  background: #9c27b0;
  color: white;
  border: none;
  border-radius: 6px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: background 0.3s;
}

.friend-btn:hover {
  background: #7b1fa2;
}

.lobby-btn {
  padding: 8px 16px;
  background: #ff9800;
  color: white;
  border: none;
  border-radius: 6px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: background 0.3s;
}

.lobby-btn:hover {
  background: #f57c00;
}

.logout-btn {
  padding: 8px 16px;
  background: #f44336;
  color: white;
  border: none;
  border-radius: 6px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: background 0.3s;
}

.logout-btn:hover:not(:disabled) {
  background: #d32f2f;
}

.logout-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}

.home-content {
  max-width: 1200px;
  margin: 0 auto;
}

.welcome-card {
  background: white;
  border-radius: 12px;
  box-shadow: 0 4px 20px rgba(0, 0, 0, 0.1);
  padding: 40px;
  text-align: center;
}

.welcome-card h2 {
  color: #333;
  font-size: 32px;
  margin-bottom: 20px;
}

.welcome-card p {
  color: #666;
  font-size: 18px;
  margin-bottom: 10px;
}

.token-info {
  margin-top: 20px;
  padding: 15px;
  background: #f0f7ff;
  border-radius: 8px;
  color: #1976d2;
  font-size: 14px;
}

.error-message {
  margin-top: 20px;
  padding: 15px;
  background: #fee;
  border-radius: 8px;
  color: #c33;
  font-size: 14px;
  border: 1px solid #fcc;
}
</style>
