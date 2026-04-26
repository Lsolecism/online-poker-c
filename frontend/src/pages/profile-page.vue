<script setup>
import { ref, onMounted, watch } from 'vue'
import { getProfile, updateProfile, changePassword } from '../utils/api.js'

// 导入图标
import personIcon from '../assets/icon/人物.png'
import idCardIcon from '../assets/icon/id card.png'
import emailIcon from '../assets/icon/邮箱.png'
import phoneIcon from '../assets/icon/手机号码.png'
import genderIcon from '../assets/icon/性别.png'
import timeIcon from '../assets/icon/创建时间.png'
import onlineStatusIcon from '../assets/icon/在线状态.png'
import accountStatusIcon from '../assets/icon/账户状态.png'
import passwordIcon from '../assets/icon/密码.png'
import keyIcon from '../assets/icon/钥匙.png'
import refreshIcon from '../assets/icon/刷新.png'
import ageIcon from '../assets/icon/年龄.png'
import backImg from '../assets/bgImg/back.jpg'


const emit = defineEmits(['back-to-home', 'token-expired'])

const userInfo = ref(null)
const loading = ref(true)
const error = ref(null)
const isEditing = ref(false)
const saving = ref(false)
const editForm = ref({})
const showPasswordDialog = ref(false)
const passwordForm = ref({
  oldPassword: '',
  newPassword: '',
  confirmPassword: ''
})
const changingPassword = ref(false)

// 加载用户信息
const loadUserInfo = async () => {
  loading.value = true
  error.value = null
  try {
    const data = await getProfile()
    userInfo.value = data
    // 初始化编辑表单（不包含金币，金币不允许修改）
    editForm.value = {
      name: data.name || '',
      age: data.age || '',
      phone: data.phone || '',
      sex: data.sex !== undefined ? data.sex : 0
    }
  } catch (err) {
    console.error('获取用户信息失败:', err)
    // 如果是 401 错误（token 过期或无效），通知父组件跳转到登录页
    if (err.status === 401) {
      error.value = '登录已过期，请重新登录'
      // 延迟一下，让用户看到错误提示，然后跳转
      setTimeout(() => {
        emit('token-expired')
      }, 1500)
    } else {
      error.value = err.data?.message || err.message || '获取用户信息失败'
    }
  } finally {
    loading.value = false
  }
}


onMounted(() => {
  loadUserInfo()
})

const handleBack = () => {
  emit('back-to-home')
}

// 进入编辑模式
const startEdit = () => {
  isEditing.value = true
}

// 取消编辑
const cancelEdit = () => {
  isEditing.value = false
  // 恢复原始值（不包含金币）
  if (userInfo.value) {
    editForm.value = {
      name: userInfo.value.name || '',
      age: userInfo.value.age || '',
      phone: userInfo.value.phone || '',
      sex: userInfo.value.sex !== undefined ? userInfo.value.sex : 0
    }
  }
}

// 保存编辑
const saveEdit = async () => {
  saving.value = true
  error.value = null
  
  try {
    // 构建更新数据（只包含有变化的字段）
    const updateData = {}
    
    if (editForm.value.name !== (userInfo.value.name || '')) {
      updateData.name = editForm.value.name
    }
    if (editForm.value.age !== (userInfo.value.age || '')) {
      updateData.age = parseInt(editForm.value.age) || 0
    }
    if (editForm.value.phone !== (userInfo.value.phone || '')) {
      updateData.phone = editForm.value.phone
    }
    if (editForm.value.sex !== (userInfo.value.sex !== undefined ? userInfo.value.sex : 0)) {
      updateData.sex = parseInt(editForm.value.sex) || 0
    }
    // 金币不允许修改，不包含在更新数据中
    
    // 如果没有变化，直接退出编辑模式
    if (Object.keys(updateData).length === 0) {
      isEditing.value = false
      saving.value = false
      return
    }
    
    // 调用更新 API
    await updateProfile(updateData)
    
    // 重新加载用户信息
    await loadUserInfo()
    
    // 退出编辑模式
    isEditing.value = false
  } catch (err) {
    console.error('更新用户信息失败:', err)
    error.value = err.data?.message || err.message || '更新用户信息失败'
  } finally {
    saving.value = false
  }
}


// 格式化性别
const formatSex = (sex) => {
  switch (sex) {
    case 1:
      return '男'
    case 2:
      return '女'
    default:
      return '未知'
  }
}

// 格式化时间戳
const formatDate = (timestamp) => {
  if (!timestamp) return '未设置'
  const date = new Date(timestamp * 1000)
  return date.toLocaleString('zh-CN')
}

// 打开修改密码对话框
const openPasswordDialog = () => {
  passwordForm.value = {
    oldPassword: '',
    newPassword: '',
    confirmPassword: ''
  }
  showPasswordDialog.value = true
  error.value = null
}

// 关闭修改密码对话框
const closePasswordDialog = () => {
  showPasswordDialog.value = false
  passwordForm.value = {
    oldPassword: '',
    newPassword: '',
    confirmPassword: ''
  }
  error.value = null
}

// 修改密码
const handleChangePassword = async () => {
  changingPassword.value = true
  error.value = null

  // 验证输入
  if (!passwordForm.value.oldPassword || !passwordForm.value.newPassword || !passwordForm.value.confirmPassword) {
    error.value = '请填写所有字段'
    changingPassword.value = false
    return
  }

  if (passwordForm.value.newPassword.length < 6) {
    error.value = '新密码长度至少为6位'
    changingPassword.value = false
    return
  }

  if (passwordForm.value.newPassword !== passwordForm.value.confirmPassword) {
    error.value = '两次输入的新密码不一致'
    changingPassword.value = false
    return
  }

  if (passwordForm.value.oldPassword === passwordForm.value.newPassword) {
    error.value = '新密码不能与旧密码相同'
    changingPassword.value = false
    return
  }

  try {
    await changePassword(passwordForm.value.oldPassword, passwordForm.value.newPassword)
    // 修改成功
    closePasswordDialog()
    alert('密码修改成功')
  } catch (err) {
    console.error('修改密码失败:', err)
    error.value = err.data?.message || err.message || '修改密码失败'
  } finally {
    changingPassword.value = false
  }
}
</script>

<template>
  <div class="profile-container" :style="{ backgroundImage: `url(${backImg})` }">
    <div class="profile-header">
      <button @click="handleBack" class="back-btn">
        <span class="back-icon">←</span>
        返回
      </button>
      <h1 class="page-title">
        <img :src="personIcon" alt="个人中心" class="title-icon" />
        个人中心
      </h1>
      <div v-if="!loading && !error && userInfo" class="header-actions">
        <button v-if="!isEditing" @click="startEdit" class="action-btn edit-btn">
          <span class="btn-icon">✏️</span>
          编辑
        </button>
        <template v-else>
          <button @click="saveEdit" class="action-btn save-btn" :disabled="saving">
            <span class="btn-icon">✓</span>
            {{ saving ? '保存中...' : '保存' }}
          </button>
          <button @click="cancelEdit" class="action-btn cancel-btn" :disabled="saving">
            <span class="btn-icon">✕</span>
            取消
          </button>
        </template>
      </div>
    </div>

    <div class="profile-content">
      <div v-if="loading" class="loading-card">
        <div class="loading-spinner"></div>
        <p>加载中...</p>
      </div>

      <div v-else-if="error && !userInfo" class="error-card">
        <div class="error-icon">⚠️</div>
        <p class="error-text">{{ error }}</p>
        <button @click="loadUserInfo" class="retry-btn">
          <img :src="refreshIcon" alt="重试" class="btn-icon-img" />
          重试
        </button>
      </div>

      <div v-else-if="userInfo" class="profile-wrapper">
        <div v-if="error && !isEditing" class="error-message">
          {{ error }}
        </div>
        
        <!-- 用户头像和基本信息卡片 -->
        <div class="profile-header-card">
          <div class="avatar-section">
            <div class="avatar-container">
              <div class="avatar-circle">
                <span class="avatar-text">{{ (userInfo.name || 'U').charAt(0).toUpperCase() }}</span>
              </div>
              <div class="avatar-badge" :class="{ 'online': userInfo.is_online }">
                <span class="badge-dot"></span>
              </div>
            </div>
            <div class="user-summary">
              <h2 class="user-name">{{ userInfo.name || '未设置用户名' }}</h2>
              <p class="user-id">ID: {{ userInfo.uid }}</p>
            </div>
          </div>
          <div class="money-display">
            <div class="money-label">金币</div>
            <div class="money-amount">
              <span class="money-icon">💰</span>
              <span class="money-number">{{ userInfo.money || '0' }}</span>
            </div>
          </div>
        </div>

        <!-- 基本信息卡片 -->
        <div class="info-card">
          <div class="card-header">
            <h3 class="card-title">
              <img :src="personIcon" alt="基本信息" class="card-icon" />
              基本信息
            </h3>
          </div>
          <div class="card-content">
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="idCardIcon" alt="用户ID" class="info-icon" />
                <span class="info-label">用户ID</span>
              </div>
              <span class="info-value readonly">{{ userInfo.uid }}</span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="personIcon" alt="用户名" class="info-icon" />
                <span class="info-label">用户名</span>
              </div>
              <input 
                v-if="isEditing" 
                v-model="editForm.name" 
                type="text" 
                class="edit-input"
                placeholder="请输入用户名"
                maxlength="63"
              />
              <span v-else class="info-value">{{ userInfo.name || '未设置' }}</span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="emailIcon" alt="邮箱" class="info-icon" />
                <span class="info-label">邮箱</span>
              </div>
              <span class="info-value readonly">{{ userInfo.email || '未设置' }}</span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="phoneIcon" alt="手机号" class="info-icon" />
                <span class="info-label">手机号</span>
              </div>
              <input 
                v-if="isEditing" 
                v-model="editForm.phone" 
                type="text" 
                class="edit-input"
                placeholder="请输入手机号"
                maxlength="15"
              />
              <span v-else class="info-value">{{ userInfo.phone || '未设置' }}</span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="ageIcon" alt="年龄" class="info-icon" />
                <span class="info-label">年龄</span>
              </div>
              <input 
                v-if="isEditing" 
                v-model.number="editForm.age" 
                type="number" 
                class="edit-input"
                placeholder="请输入年龄"
                min="0"
                max="150"
              />
              <span v-else class="info-value">{{ userInfo.age || '未设置' }}</span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="genderIcon" alt="性别" class="info-icon" />
                <span class="info-label">性别</span>
              </div>
              <select 
                v-if="isEditing" 
                v-model.number="editForm.sex" 
                class="edit-select"
              >
                <option :value="0">未知</option>
                <option :value="1">男</option>
                <option :value="2">女</option>
              </select>
              <span v-else class="info-value">{{ formatSex(userInfo.sex) }}</span>
            </div>
          </div>
        </div>

        <!-- 账户信息卡片 -->
        <div class="info-card">
          <div class="card-header">
            <h3 class="card-title">
              <img :src="accountStatusIcon" alt="账户信息" class="card-icon" />
              账户信息
            </h3>
          </div>
          <div class="card-content">
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="timeIcon" alt="创建时间" class="info-icon" />
                <span class="info-label">创建时间</span>
              </div>
              <span class="info-value">{{ formatDate(userInfo.created_at) }}</span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="onlineStatusIcon" alt="在线状态" class="info-icon" />
                <span class="info-label">在线状态</span>
              </div>
              <span :class="['status-badge', userInfo.is_online ? 'online' : 'offline']">
                <span class="status-dot"></span>
                {{ userInfo.is_online ? '在线' : '离线' }}
              </span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="accountStatusIcon" alt="账户状态" class="info-icon" />
                <span class="info-label">账户状态</span>
              </div>
              <span :class="['status-badge', userInfo.is_deleted ? 'deleted' : 'active']">
                {{ userInfo.is_deleted ? '已删除' : '正常' }}
              </span>
            </div>
            
            <div class="info-row">
              <div class="info-label-wrapper">
                <img :src="passwordIcon" alt="密码" class="info-icon" />
                <span class="info-label">密码</span>
              </div>
              <button @click="openPasswordDialog" class="change-password-btn">
                <img :src="keyIcon" alt="修改密码" class="btn-icon-img" />
                修改密码
              </button>
            </div>
          </div>
        </div>
      </div>
    </div>

    <!-- 修改密码对话框 -->
    <div v-if="showPasswordDialog" class="dialog-overlay" @click.self="closePasswordDialog">
      <div class="dialog-content">
        <div class="dialog-header">
          <h2>修改密码</h2>
          <button @click="closePasswordDialog" class="dialog-close-btn">×</button>
        </div>
        <div class="dialog-body">
          <div v-if="error" class="error-message">
            {{ error }}
          </div>
          <div class="form-group">
            <label>旧密码：</label>
            <input 
              v-model="passwordForm.oldPassword" 
              type="password" 
              class="form-input"
              placeholder="请输入旧密码"
              :disabled="changingPassword"
            />
          </div>
          <div class="form-group">
            <label>新密码：</label>
            <input 
              v-model="passwordForm.newPassword" 
              type="password" 
              class="form-input"
              placeholder="请输入新密码（至少6位）"
              :disabled="changingPassword"
            />
          </div>
          <div class="form-group">
            <label>确认新密码：</label>
            <input 
              v-model="passwordForm.confirmPassword" 
              type="password" 
              class="form-input"
              placeholder="请再次输入新密码"
              :disabled="changingPassword"
            />
          </div>
        </div>
        <div class="dialog-footer">
          <button @click="closePasswordDialog" class="dialog-cancel-btn" :disabled="changingPassword">取消</button>
          <button @click="handleChangePassword" class="dialog-confirm-btn" :disabled="changingPassword">
            {{ changingPassword ? '修改中...' : '确认修改' }}
          </button>
        </div>
      </div>
    </div>
  </div>
</template>

<style scoped>
.profile-container {
  min-height: 100vh;
  background-size: cover;
  background-position: center;
  background-repeat: no-repeat;
  background-attachment: fixed;
  padding: 20px;
  padding-top: 100px;
  position: relative;
}

.profile-container::before {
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

.profile-header {
  max-width: 1400px;
  margin: 0 auto 24px;
  display: flex;
  align-items: center;
  gap: 20px;
  position: relative;
  z-index: 1;
}

.header-actions {
  margin-left: auto;
  display: flex;
  gap: 12px;
}

.action-btn {
  padding: 12px 24px;
  border: none;
  border-radius: 12px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  display: flex;
  align-items: center;
  gap: 8px;
  box-shadow: 0 4px 15px rgba(0, 0, 0, 0.1);
}

.edit-btn {
  background: linear-gradient(135deg, #2196f3 0%, #1976d2 100%);
  color: white;
}

.edit-btn:hover {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(33, 150, 243, 0.3);
}

.save-btn {
  background: linear-gradient(135deg, #4caf50 0%, #45a049 100%);
  color: white;
}

.save-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(76, 175, 80, 0.3);
}

.save-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
  transform: none;
}

.cancel-btn {
  background: linear-gradient(135deg, #f5f5f5 0%, #e0e0e0 100%);
  color: #333;
}

.cancel-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(0, 0, 0, 0.15);
}

.cancel-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
  transform: none;
}

.btn-icon {
  font-size: 16px;
}

.btn-icon-img {
  width: 18px;
  height: 18px;
  object-fit: contain;
  filter: brightness(0) invert(1);
}

.back-btn {
  padding: 12px 24px;
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  color: #333;
  border: none;
  border-radius: 12px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  display: flex;
  align-items: center;
  gap: 6px;
  box-shadow: 0 4px 15px rgba(0, 0, 0, 0.1);
}

.back-btn:hover {
  background: rgba(255, 255, 255, 1);
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(0, 0, 0, 0.2);
}

.back-icon {
  font-size: 18px;
  font-weight: 700;
}

.page-title {
  color: white;
  font-size: 28px;
  margin: 0;
  display: flex;
  align-items: center;
  gap: 12px;
  font-weight: 700;
  text-shadow: 0 2px 10px rgba(0, 0, 0, 0.5), 0 0 20px rgba(0, 0, 0, 0.3);
}

.title-icon {
  width: 32px;
  height: 32px;
  object-fit: contain;
  filter: drop-shadow(0 2px 4px rgba(0, 0, 0, 0.1));
  animation: float 3s ease-in-out infinite;
}

@keyframes float {
  0%, 100% { transform: translateY(0px); }
  50% { transform: translateY(-5px); }
}

.profile-content {
  max-width: 1400px;
  margin: 0 auto;
  position: relative;
  z-index: 1;
}

.loading-card,
.error-card {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 16px;
  box-shadow: 0 8px 32px rgba(0, 0, 0, 0.1);
  padding: 60px 40px;
  text-align: center;
  border: 1px solid rgba(255, 255, 255, 0.2);
}

.loading-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 20px;
  color: #666;
  font-size: 18px;
}

.loading-spinner {
  width: 50px;
  height: 50px;
  border: 5px solid #f3f3f3;
  border-top: 5px solid #667eea;
  border-radius: 50%;
  animation: spin 1s linear infinite;
}

@keyframes spin {
  0% { transform: rotate(0deg); }
  100% { transform: rotate(360deg); }
}

.error-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 20px;
}

.error-icon {
  font-size: 64px;
  opacity: 0.8;
}

.error-text {
  color: #f44336;
  font-size: 18px;
  font-weight: 500;
  margin: 0;
}

.retry-btn {
  padding: 12px 28px;
  background: linear-gradient(135deg, #2196f3 0%, #1976d2 100%);
  color: white;
  border: none;
  border-radius: 12px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  display: flex;
  align-items: center;
  gap: 8px;
  box-shadow: 0 4px 15px rgba(33, 150, 243, 0.3);
}

.retry-btn:hover {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(33, 150, 243, 0.4);
}

.retry-btn .btn-icon-img {
  filter: brightness(0) invert(1);
  animation: rotate 2s linear infinite;
}

@keyframes rotate {
  from { transform: rotate(0deg); }
  to { transform: rotate(360deg); }
}

.profile-wrapper {
  display: flex;
  flex-direction: column;
  gap: 24px;
}

/* 用户头像和基本信息卡片 */
.profile-header-card {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 20px;
  box-shadow: 0 8px 32px rgba(0, 0, 0, 0.1);
  padding: 40px;
  border: 1px solid rgba(255, 255, 255, 0.2);
  display: flex;
  justify-content: space-between;
  align-items: center;
  gap: 40px;
  transition: transform 0.3s, box-shadow 0.3s;
}

.profile-header-card:hover {
  transform: translateY(-4px);
  box-shadow: 0 12px 40px rgba(0, 0, 0, 0.15);
}

.avatar-section {
  display: flex;
  align-items: center;
  gap: 24px;
  flex: 1;
}

.avatar-container {
  position: relative;
}

.avatar-circle {
  width: 100px;
  height: 100px;
  border-radius: 50%;
  background: linear-gradient(135deg, #ff6b9d 0%, #c44569 100%);
  display: flex;
  align-items: center;
  justify-content: center;
  box-shadow: 0 8px 24px rgba(255, 107, 157, 0.3);
  position: relative;
  overflow: hidden;
}

.avatar-circle::before {
  content: '';
  position: absolute;
  top: -50%;
  left: -50%;
  width: 200%;
  height: 200%;
  background: radial-gradient(circle, rgba(255, 255, 255, 0.3) 0%, transparent 70%);
  animation: shimmer 3s infinite;
}

@keyframes shimmer {
  0%, 100% { transform: translate(0, 0) rotate(0deg); }
  50% { transform: translate(50%, 50%) rotate(180deg); }
}

.avatar-text {
  font-size: 42px;
  font-weight: 700;
  color: white;
  text-shadow: 0 2px 10px rgba(0, 0, 0, 0.2);
  position: relative;
  z-index: 1;
}

.avatar-badge {
  position: absolute;
  bottom: 4px;
  right: 4px;
  width: 28px;
  height: 28px;
  border-radius: 50%;
  background: white;
  display: flex;
  align-items: center;
  justify-content: center;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.2);
  border: 3px solid white;
}

.badge-dot {
  width: 16px;
  height: 16px;
  border-radius: 50%;
  background: #95a5a6;
  transition: background 0.3s;
}

.avatar-badge.online .badge-dot {
  background: #2ecc71;
  box-shadow: 0 0 8px rgba(46, 204, 113, 0.6);
}

.user-summary {
  flex: 1;
}

.user-name {
  margin: 0 0 8px 0;
  font-size: 28px;
  font-weight: 700;
  color: #333;
}

.user-id {
  margin: 0;
  font-size: 14px;
  color: #999;
  font-weight: 500;
}

.money-display {
  text-align: right;
  padding: 20px 32px;
  background: linear-gradient(135deg, #ffd700 0%, #ffed4e 100%);
  border-radius: 16px;
  box-shadow: 0 4px 20px rgba(255, 215, 0, 0.3);
  min-width: 150px;
}

.money-label {
  font-size: 13px;
  color: #b8860b;
  font-weight: 600;
  margin-bottom: 8px;
  text-transform: uppercase;
  letter-spacing: 1px;
}

.money-amount {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 8px;
}

.money-icon {
  font-size: 32px;
}

.money-number {
  font-size: 32px;
  font-weight: 700;
  color: #b8860b;
  text-shadow: 0 2px 4px rgba(0, 0, 0, 0.1);
}

/* 信息卡片 */
.info-card {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 20px;
  box-shadow: 0 8px 32px rgba(0, 0, 0, 0.1);
  border: 1px solid rgba(255, 255, 255, 0.2);
  overflow: hidden;
  transition: transform 0.3s, box-shadow 0.3s;
}

.info-card:hover {
  transform: translateY(-2px);
  box-shadow: 0 12px 40px rgba(0, 0, 0, 0.15);
}

.card-header {
  background: linear-gradient(135deg, #f8f9fa 0%, #e9ecef 100%);
  padding: 24px 32px;
  border-bottom: 2px solid #e0e0e0;
}

.card-title {
  margin: 0;
  font-size: 20px;
  font-weight: 700;
  color: #333;
  display: flex;
  align-items: center;
  gap: 12px;
}

.card-icon {
  width: 24px;
  height: 24px;
  object-fit: contain;
  transition: transform 0.3s;
}

.card-title:hover .card-icon {
  transform: scale(1.1) rotate(5deg);
}

.card-content {
  padding: 24px 32px;
}

.info-row {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 18px 0;
  border-bottom: 1px solid #f0f0f0;
  transition: background 0.2s;
  border-radius: 8px;
  margin: 0 -16px;
  padding-left: 16px;
  padding-right: 16px;
}

.info-row:last-child {
  border-bottom: none;
}

.info-row:hover {
  background: #f8f9fa;
}

.info-label-wrapper {
  display: flex;
  align-items: center;
  gap: 12px;
  min-width: 140px;
}

.info-label-wrapper .info-icon {
  transition: transform 0.2s;
}

.info-row:hover .info-label-wrapper .info-icon {
  transform: scale(1.1);
}

.info-icon {
  width: 24px;
  height: 24px;
  object-fit: contain;
  flex-shrink: 0;
  filter: drop-shadow(0 1px 2px rgba(0, 0, 0, 0.1));
}

.info-label {
  color: #666;
  font-size: 15px;
  font-weight: 500;
}

.info-value {
  color: #333;
  font-size: 16px;
  font-weight: 500;
  text-align: right;
  flex: 1;
}

.info-value.readonly {
  color: #999;
  font-style: italic;
}

.edit-input,
.edit-select {
  flex: 1;
  padding: 12px 16px;
  border: 2px solid #e0e0e0;
  border-radius: 10px;
  font-size: 15px;
  color: #333;
  background: white;
  transition: all 0.3s;
  max-width: 300px;
  margin-left: auto;
}

.edit-input:focus,
.edit-select:focus {
  outline: none;
  border-color: #667eea;
  box-shadow: 0 0 0 4px rgba(102, 126, 234, 0.1);
  transform: translateY(-1px);
}

.edit-select {
  cursor: pointer;
}

.error-message {
  margin-bottom: 24px;
  padding: 16px 20px;
  background: linear-gradient(135deg, #ff6b6b 0%, #ee5a6f 100%);
  color: white;
  border-radius: 12px;
  font-size: 14px;
  font-weight: 500;
  box-shadow: 0 4px 15px rgba(238, 90, 111, 0.3);
  animation: slideDown 0.3s ease-out;
}

.status-badge {
  display: inline-flex;
  align-items: center;
  gap: 6px;
  padding: 8px 16px;
  border-radius: 20px;
  font-size: 13px;
  font-weight: 600;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.1);
}

.status-dot {
  width: 10px;
  height: 10px;
  border-radius: 50%;
  background: currentColor;
  box-shadow: 0 0 6px currentColor;
}

.status-badge.online {
  background: linear-gradient(135deg, #d4edda 0%, #c3e6cb 100%);
  color: #155724;
}

.status-badge.online .status-dot {
  background: #28a745;
  box-shadow: 0 0 8px rgba(40, 167, 69, 0.6);
}

.status-badge.offline {
  background: linear-gradient(135deg, #f5f5f5 0%, #e8e8e8 100%);
  color: #6c757d;
}

.status-badge.active {
  background: linear-gradient(135deg, #d1ecf1 0%, #bee5eb 100%);
  color: #0c5460;
}

.status-badge.deleted {
  background: linear-gradient(135deg, #f8d7da 0%, #f5c6cb 100%);
  color: #721c24;
}

.change-password-btn {
  padding: 10px 20px;
  background: linear-gradient(135deg, #ff9800 0%, #f57c00 100%);
  color: white;
  border: none;
  border-radius: 10px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  display: flex;
  align-items: center;
  gap: 8px;
  margin-left: auto;
  box-shadow: 0 4px 15px rgba(255, 152, 0, 0.3);
}

.change-password-btn:hover {
  transform: translateY(-2px);
  box-shadow: 0 6px 20px rgba(255, 152, 0, 0.4);
}

.change-password-btn .btn-icon-img {
  filter: brightness(0) invert(1);
}

/* 对话框样式 */
.dialog-overlay {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  background: rgba(0, 0, 0, 0.6);
  backdrop-filter: blur(4px);
  display: flex;
  align-items: center;
  justify-content: center;
  z-index: 1000;
  animation: fadeIn 0.3s ease-out;
}

@keyframes fadeIn {
  from { opacity: 0; }
  to { opacity: 1; }
}

.dialog-content {
  background: rgba(255, 255, 255, 0.98);
  backdrop-filter: blur(15px);
  border-radius: 20px;
  width: 90%;
  max-width: 520px;
  box-shadow: 0 12px 48px rgba(0, 0, 0, 0.4);
  animation: slideUp 0.3s ease-out;
  overflow: hidden;
  position: relative;
  z-index: 1001;
}

@keyframes slideUp {
  from {
    opacity: 0;
    transform: translateY(30px);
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
  padding: 24px 32px;
  border-bottom: 2px solid #f0f0f0;
  background: linear-gradient(135deg, #f8f9fa 0%, #e9ecef 100%);
}

.dialog-header h2 {
  margin: 0;
  color: #333;
  font-size: 22px;
  font-weight: 700;
  display: flex;
  align-items: center;
  gap: 12px;
}

.dialog-close-btn {
  background: rgba(0, 0, 0, 0.05);
  border: none;
  font-size: 24px;
  color: #666;
  cursor: pointer;
  padding: 0;
  width: 36px;
  height: 36px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 50%;
  transition: all 0.3s;
}

.dialog-close-btn:hover {
  background: rgba(0, 0, 0, 0.1);
  color: #333;
  transform: rotate(90deg);
}

.dialog-body {
  padding: 32px;
}

.form-group {
  margin-bottom: 24px;
}

.form-group:last-of-type {
  margin-bottom: 0;
}

.form-group label {
  display: block;
  margin-bottom: 10px;
  color: #333;
  font-size: 14px;
  font-weight: 600;
}

.form-input {
  width: 100%;
  padding: 14px 16px;
  border: 2px solid #e0e0e0;
  border-radius: 10px;
  font-size: 15px;
  color: #333;
  background: white;
  transition: all 0.3s;
  box-sizing: border-box;
}

.form-input:focus {
  outline: none;
  border-color: #667eea;
  box-shadow: 0 0 0 4px rgba(102, 126, 234, 0.1);
  transform: translateY(-1px);
}

.form-input:disabled {
  background: #f5f5f5;
  cursor: not-allowed;
  border-color: #e0e0e0;
}

.dialog-footer {
  display: flex;
  justify-content: flex-end;
  gap: 12px;
  padding: 24px 32px;
  border-top: 2px solid #f0f0f0;
  background: #fafafa;
}

.dialog-cancel-btn,
.dialog-confirm-btn {
  padding: 12px 28px;
  border: none;
  border-radius: 10px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  transition: all 0.3s;
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.1);
}

.dialog-cancel-btn {
  background: linear-gradient(135deg, #f5f5f5 0%, #e0e0e0 100%);
  color: #333;
}

.dialog-cancel-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 4px 12px rgba(0, 0, 0, 0.15);
}

.dialog-confirm-btn {
  background: linear-gradient(135deg, #4caf50 0%, #45a049 100%);
  color: white;
}

.dialog-confirm-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 4px 12px rgba(76, 175, 80, 0.3);
}

.dialog-cancel-btn:disabled,
.dialog-confirm-btn:disabled {
  opacity: 0.5;
  cursor: not-allowed;
  transform: none;
  box-shadow: none;
}

/* 响应式设计 */
@media (max-width: 768px) {
  .profile-header {
    flex-wrap: wrap;
  }
  
  .profile-header-card {
    flex-direction: column;
    align-items: flex-start;
    gap: 24px;
  }
  
  .money-display {
    width: 100%;
    text-align: left;
  }
  
  .info-row {
    flex-direction: column;
    align-items: flex-start;
    gap: 12px;
  }
  
  .info-value,
  .edit-input,
  .edit-select {
    width: 100%;
    max-width: 100%;
    margin-left: 0;
  }
  
  .header-actions {
    width: 100%;
    justify-content: flex-end;
  }
}

@media (max-width: 480px) {
  .profile-container {
    padding: 12px;
    padding-top: 100px;
  }
  
  .profile-header-card,
  .info-card {
    padding: 24px;
  }
  
  .card-content {
    padding: 20px;
  }
  
  .avatar-circle {
    width: 80px;
    height: 80px;
  }
  
  .avatar-text {
    font-size: 36px;
  }
  
  .user-name {
    font-size: 24px;
  }
}
</style>

