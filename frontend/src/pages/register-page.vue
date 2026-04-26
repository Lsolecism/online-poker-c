<script setup>
import { ref, reactive } from 'vue'
import { register } from '../utils/api.js'
import backImg from '../assets/bgImg/back.jpg'

const emit = defineEmits(['switch-to-login'])

const formData = reactive({
  name: '',
  email: '',
  password: '',
  confirmPassword: ''
})

const error = ref(null)
const success = ref(false)
const loading = ref(false)

const handleSubmit = async () => {
  error.value = null
  success.value = false
  loading.value = true

  try {
    // 基本验证
    if (!formData.name || !formData.email || !formData.password) {
      throw new Error('请填写所有必填项')
    }

    if (formData.password.length < 6) {
      throw new Error('密码长度至少为6位')
    }

    if (formData.password !== formData.confirmPassword) {
      throw new Error('两次输入的密码不一致')
    }

    const data = await register(formData.name, formData.email, formData.password)
    console.log('注册成功:', data)
    
    success.value = true
    
    // 注册成功后，延迟跳转到登录页
    setTimeout(() => {
      emit('switch-to-login')
    }, 2000)
  } catch (err) {
    error.value = err.data?.message || err.message || '注册失败，请稍后重试'
    console.error('注册失败:', err)
  } finally {
    loading.value = false
  }
}
</script>

<template>
  <div class="register-container" :style="{ backgroundImage: `url(${backImg})` }">
    <div class="register-box">
      <h1 class="game-title">斗地主小游戏</h1>
      <h2 class="register-title">用户注册</h2>
      
      <form @submit.prevent="handleSubmit" class="register-form">
        <div class="form-group">
          <label for="name">用户名</label>
          <input
            id="name"
            v-model="formData.name"
            type="text"
            placeholder="请输入用户名"
            required
            :disabled="loading"
          />
        </div>

        <div class="form-group">
          <label for="email">邮箱</label>
          <input
            id="email"
            v-model="formData.email"
            type="email"
            placeholder="请输入邮箱"
            required
            :disabled="loading"
          />
        </div>

        <div class="form-group">
          <label for="password">密码</label>
          <input
            id="password"
            v-model="formData.password"
            type="password"
            placeholder="请输入密码（至少6位）"
            required
            :disabled="loading"
            minlength="6"
          />
        </div>

        <div class="form-group">
          <label for="confirmPassword">确认密码</label>
          <input
            id="confirmPassword"
            v-model="formData.confirmPassword"
            type="password"
            placeholder="请再次输入密码"
            required
            :disabled="loading"
            minlength="6"
          />
        </div>

        <div v-if="error" class="error-message">
          {{ error }}
        </div>

        <div v-if="success" class="success-message">
          注册成功！正在跳转到登录页面...
        </div>

        <button type="submit" class="submit-btn" :disabled="loading || success">
          {{ loading ? '注册中...' : success ? '注册成功' : '注册' }}
        </button>

        <div class="form-footer">
          <span>已有账号？</span>
          <a href="#" @click.prevent="$emit('switch-to-login')" class="link">立即登录</a>
        </div>
      </form>
    </div>
  </div>
</template>

<style scoped>
.register-container {
  min-height: 100vh;
  display: flex;
  align-items: center;
  justify-content: center;
  background-size: cover;
  background-position: center;
  background-repeat: no-repeat;
  padding: 20px;
  position: relative;
}

.register-container::before {
  content: '';
  position: absolute;
  top: 0;
  left: 0;
  right: 0;
  bottom: 0;
  background: rgba(0, 0, 0, 0.3);
  z-index: 0;
}

.register-box {
  background: rgba(255, 255, 255, 0.95);
  backdrop-filter: blur(10px);
  border-radius: 12px;
  box-shadow: 0 10px 40px rgba(0, 0, 0, 0.3);
  padding: 40px;
  width: 100%;
  max-width: 400px;
  position: relative;
  z-index: 1;
}

.game-title {
  text-align: center;
  margin-bottom: 10px;
  color: #667eea;
  font-size: 32px;
  font-weight: 700;
  text-shadow: 2px 2px 4px rgba(0, 0, 0, 0.1);
  letter-spacing: 2px;
}

.register-title {
  text-align: center;
  margin-bottom: 30px;
  color: #555;
  font-size: 24px;
  font-weight: 600;
}

.register-form {
  display: flex;
  flex-direction: column;
  gap: 20px;
}

.form-group {
  display: flex;
  flex-direction: column;
  gap: 8px;
}

.form-group label {
  font-weight: 500;
  color: #555;
  font-size: 14px;
}

.form-group input {
  padding: 12px 16px;
  border: 2px solid #e0e0e0;
  border-radius: 8px;
  font-size: 16px;
  transition: border-color 0.3s;
}

.form-group input:focus {
  outline: none;
  border-color: #667eea;
}

.form-group input:disabled {
  background-color: #f5f5f5;
  cursor: not-allowed;
}

.error-message {
  background-color: #fee;
  color: #c33;
  padding: 12px;
  border-radius: 6px;
  font-size: 14px;
  border: 1px solid #fcc;
}

.success-message {
  background-color: #efe;
  color: #3c3;
  padding: 12px;
  border-radius: 6px;
  font-size: 14px;
  border: 1px solid #cfc;
}

.submit-btn {
  padding: 14px;
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  color: white;
  border: none;
  border-radius: 8px;
  font-size: 16px;
  font-weight: 600;
  cursor: pointer;
  transition: transform 0.2s, box-shadow 0.2s;
  margin-top: 10px;
}

.submit-btn:hover:not(:disabled) {
  transform: translateY(-2px);
  box-shadow: 0 5px 15px rgba(102, 126, 234, 0.4);
}

.submit-btn:active:not(:disabled) {
  transform: translateY(0);
}

.submit-btn:disabled {
  opacity: 0.6;
  cursor: not-allowed;
}

.form-footer {
  text-align: center;
  margin-top: 20px;
  color: #666;
  font-size: 14px;
}

.form-footer .link {
  color: #667eea;
  text-decoration: none;
  font-weight: 500;
  margin-left: 5px;
  cursor: pointer;
}

.form-footer .link:hover {
  text-decoration: underline;
}
</style>

