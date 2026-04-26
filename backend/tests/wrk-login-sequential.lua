-- wrk-login-sequential.lua
-- 顺序登录测试脚本，使用prepare-test-users.sh注册的测试账户
-- 从test-users.txt文件中读取用户列表

-- 全局变量
local users = {}
local user_index = 1

-- 初始化
function init(args)
   -- 从test-users.txt文件中加载用户列表
   local file = io.open("test-users.txt", "r")
   if file then
      for line in file:lines() do
         -- 跳过注释行和空行
         if not line:match("^#") and not line:match("^%s*$") and line:match(":") then
            local email, password = line:match("([^:]+):(.+)")
            if email and password then
               table.insert(users, {email = email, password = password})
            end
         end
      end
      io.close(file)
   end
   
   -- 如果没有加载到用户，使用默认用户（与prepare-test-users.sh格式一致）
   if #users == 0 then
      -- 使用与prepare-test-users.sh相同的格式
      for i = 1, 100 do
         table.insert(users, {
            email = string.format("testuser-verdwadawdaarttawdion2%d@test.com", i),
            password = "123456"
         })
      end
   end
   
   -- 初始化随机种子
   math.randomseed(os.time())
end

-- 每个请求执行前调用
function request()
   -- 如果用户列表为空，使用默认格式
   if #users == 0 then
      local counter = (user_index % 100) + 1
      local email = string.format("testuser-verdwadawdaarttawdion2%d@test.com", counter)
      local password = "123456"
      user_index = user_index + 1
      
      local body = string.format('{"email":"%s","password":"%s"}', email, password)
      return wrk.format("POST", "/api/user/login", 
         {
            ["Content-Type"] = "application/json"
         },
         body)
   end
   
   -- 循环使用用户列表
   local user = users[user_index]
   user_index = user_index + 1
   if user_index > #users then
      user_index = 1
   end
   
   -- 构建请求体
   local body = string.format('{"email":"%s","password":"%s"}', 
                              user.email, user.password)
   
   -- 返回请求
   return wrk.format("POST", "/api/user/login", 
      {
         ["Content-Type"] = "application/json"
      },
      body)
end

-- 响应处理
function response(status, headers, body)
   if status == 200 then
      -- 登录成功
   else
      print("登录失败: " .. status .. " - " .. body)
   end
end

