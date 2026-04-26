<script setup>
import { ref, onMounted } from 'vue'
import { tokenManager, logout, getProfile } from '../utils/api.js'

const emit = defineEmits(['navigate'])

const userInfo = ref(null)
const loading = ref(false)
const profileLoading = ref(false)

// 加载用户信息
const loadUserInfo = async () => {
  profileLoading.value = true
  try {
    const data = await getProfile()
    userInfo.value = data
  } catch (err) {
    console.error('获取用户信息失败:', err)
  } finally {
    profileLoading.value = false
  }
}

const handleNavigate = (page) => {
  emit('navigate', page)
}

const handleLogout = async () => {
  loading.value = true
  try {
    await logout()
    handleNavigate('login')
  } catch (err) {
    console.error('登出失败:', err)
    // 即使失败也清除本地 token 并跳转
    setTimeout(() => {
      handleNavigate('login')
    }, 2000)
  } finally {
    loading.value = false
  }
}

onMounted(async () => {
  if (tokenManager.hasToken()) {
    await loadUserInfo()
  }
})
</script>

<template>
  <div class="top-navbar">
    <div class="navbar-content">
      <div class="navbar-left">
        <!-- 左侧空白区域，用于平衡布局 -->
      </div>
      
      <div class="navbar-center">
        <h1 class="navbar-title">斗地主小游戏</h1>
      </div>
      
      <div class="navbar-right">
        <div class="navbar-links">
          <button @click="handleNavigate('friend')" class="nav-link">好友管理</button>
          <button @click="handleNavigate('profile')" class="nav-link">个人中心</button>
        </div>
        <div v-if="profileLoading" class="loading-text">加载中...</div>
        <template v-else-if="userInfo">
          <span class="user-name">{{ userInfo.name || '未设置' }}</span>
          <span class="user-money">
            <span class="money-icon">💰</span>
            {{ userInfo.money || '0' }}
          </span>
          <button @click="handleLogout" class="logout-btn" :disabled="loading">
            {{ loading ? '登出中...' : '登出' }}
          </button>
        </template>
      </div>
    </div>
  </div>
</template>

<style scoped>
.top-navbar {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  z-index: 1000;
  background: transparent;
}

.navbar-content {
  max-width: 1400px;
  margin: 0 auto;
  padding: 15px 20px;
  display: grid;
  grid-template-columns: 1fr auto 1fr;
  align-items: center;
  gap: 20px;
}

.navbar-left {
  /* 左侧空白区域，用于平衡布局 */
}

.navbar-center {
  display: flex;
  justify-content: center;
  align-items: center;
}

.navbar-title {
  color: #667eea;
  font-size: 30px;
  font-weight: 800;
  margin: 0;
  text-align: center;
  letter-spacing: 3px;
  text-shadow: 
    0 2px 8px rgba(102, 126, 234, 0.4),
    0 0 20px rgba(102, 126, 234, 0.3),
    0 4px 12px rgba(0, 0, 0, 0.3),
    2px 2px 4px rgba(0, 0, 0, 0.2);
  position: relative;
  padding: 8px 20px;
  background: rgba(255, 255, 255, 0.15);
  backdrop-filter: blur(5px);
  border-radius: 12px;
  border: 2px solid rgba(102, 126, 234, 0.3);
  box-shadow: 0 4px 15px rgba(102, 126, 234, 0.2);
}

.navbar-right {
  display: flex;
  align-items: center;
  gap: 12px;
  justify-content: flex-end;
}

.navbar-links {
  display: flex;
  gap: 10px;
  margin-right: 12px;
}

.nav-link {
  padding: 8px 16px;
  background: rgba(33, 150, 243, 0.9);
  backdrop-filter: blur(5px);
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 2px 8px rgba(33, 150, 243, 0.2);
}

.nav-link:hover {
  background: rgba(25, 118, 210, 0.95);
  transform: translateY(-1px);
  box-shadow: 0 4px 12px rgba(33, 150, 243, 0.3);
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
  background: rgba(245, 245, 245, 0.9);
  backdrop-filter: blur(5px);
  border-radius: 8px;
  border: 1px solid rgba(0, 0, 0, 0.05);
}

.user-money {
  display: flex;
  align-items: center;
  gap: 5px;
  color: #ff9800;
  font-size: 16px;
  font-weight: 600;
  padding: 8px 12px;
  background: rgba(255, 243, 224, 0.9);
  backdrop-filter: blur(5px);
  border-radius: 8px;
  border: 1px solid rgba(255, 152, 0, 0.2);
}

.money-icon {
  font-size: 18px;
}

.logout-btn {
  padding: 8px 16px;
  background: rgba(244, 67, 54, 0.9);
  backdrop-filter: blur(5px);
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 14px;
  font-weight: 500;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 2px 8px rgba(244, 67, 54, 0.2);
}

.logout-btn:hover:not(:disabled) {
  background: rgba(211, 47, 47, 0.95);
  transform: translateY(-1px);
  box-shadow: 0 4px 12px rgba(244, 67, 54, 0.3);
}

.logout-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}
</style>

