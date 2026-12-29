<script setup lang="tsx">
import { onMounted, ref, watch } from 'vue'
import { useRoute, useRouter } from 'vue-router'
import { useLoading, useNaiveForm } from '@/hooks'
import { useResponsiveHeight } from '@/hooks/useResponsiveHeight'
import CardHeader from '@/components/common/CardHeader.vue'
import { useAuthStore } from '@/store/auth'
import { capacitySummary, capacityWarning, fetchAiCapacity, triggerAiTaskReload, type AiCapacity } from '@/services/aiTask'
import AlgoConfigCards from './AlgoConfigCards.vue'

const route = useRoute()
const router = useRouter()
const authStore = useAuthStore()
const { loading, startLoading, endLoading } = useLoading(false)
const { formRef, validate } = useNaiveForm()

// 响应式高度计算 - 适配autofit缩放 (278px是表单上方的固定高度)
const { height: formHeight } = useResponsiveHeight(278)


const channelOpts = ref<{ label: string, value: string }[]>([])
const algoModeList = ref<API.GetAlgoModeDropdownResult[]>([])

// 任务编码（用于编辑模式）
const taskId = ref(route.params.id as string || '')
const taskDetail = ref<API.GetTaskDetailResult | null>(null)

interface TaskForm {
  code: string
  remark: string
  channelId?: string
  reportAddress: string
  frameInterval: number
  detectThreshold: number
  cooldownTime: number
  videoDuration: number
  detectSection: number
}
// 表单数据
const formModel = ref<TaskForm>({
  code: '',
  remark: '',
  channelId: undefined,
  reportAddress: '',
  frameInterval: 1,
  detectThreshold: 30,
  cooldownTime: 3,
  videoDuration: 10,
  detectSection: 30,
})

const selectedAlgoIds = ref<string[]>([]) // 选中的算法ID数组（用于界面绑定）
const algoConfigRef = ref<InstanceType<typeof AlgoConfigCards> | null>(null)

// 2026-12-15 (v1.4.72) 设备性能瓶颈提示：AI 进程容量接口（不拦截保存，只提示）。
const capacity = ref<AiCapacity | null>(null)
let capacityTimer: ReturnType<typeof setTimeout> | null = null
const originalAlgoCount = computed(() => (taskDetail.value?.taskAlgoResult || []).length)

function collectAlgoRequests(): API.TaskAlgoRequest[] {
  try {
    return (algoConfigRef.value?.collect?.() || []) as API.TaskAlgoRequest[]
  }
  catch {
    return []
  }
}

function pickDetectInterval(): number {
  try {
    for (const a of collectAlgoRequests()) {
      for (const c of (a.valueConfig || [])) {
        if (c.code === 'detect_interval_ms' && Number(c.configValue) > 0)
          return Number(c.configValue)
      }
    }
  }
  catch {}
  return 300
}

function estimateParams() {
  const selected = selectedAlgoIds.value || []
  if (isEditMode.value) {
    return {
      add_tasks: 0,
      add_algos: selected.length - originalAlgoCount.value,
      detect_interval_ms: pickDetectInterval(),
    }
  }
  return {
    add_tasks: 1,
    // 选中的每个算法 1 个模型实例 + 人员底座 1 个（与 aidetect models 列表一致）
    add_algos: selected.length + (selected.length > 0 ? 1 : 0),
    detect_interval_ms: pickDetectInterval(),
  }
}

async function refreshCapacity() {
  const cap = await fetchAiCapacity(authStore.rawAccessToken, estimateParams())
  if (cap)
    capacity.value = cap
}

function scheduleCapacity() {
  if (capacityTimer)
    clearTimeout(capacityTimer)
  capacityTimer = setTimeout(() => { void refreshCapacity() }, 600)
}

const capWarn = computed(() => capacityWarning(capacity.value))
const capSummaryText = computed(() => capacitySummary(capacity.value))
watch(selectedAlgoIds, () => { scheduleCapacity() }, { deep: true })

// 表单验证规则
const rules = {
  code: [{ required: true, message: '请输入任务编号' }, { message: '编码不超过50个字符', trigger: ['input', 'blur'], max: 50 }],
  remark: [{ required: true, message: '请输入任务描述' }, { message: '描述不超过100个字符', trigger: ['input', 'blur'], max: 100 }],
  channelId: [{ required: true, message: '请输入视频编号' }],
  reportAddress: [
    { required: true, message: '请输入上报地址URL' },
    { message: 'URL不超过255个字符', trigger: ['input', 'blur'], max: 255 },
    {
      validator: (_rule: any, value: string) => {
        if (!value)
          return true
        return /^https?:\/\/[^\s]+$/i.test(value.trim())
      },
      message: '请输入以 http:// 或 https:// 开头的有效URL',
      trigger: ['input', 'blur'],
    },
  ],
  frameInterval: [{ required: true, message: '请输入间隔帧数' }, { type: 'number' as const, min: 2, message: '间隔帧数必须大于等于2', trigger: ['input', 'blur'] }],
  detectThreshold: [{ required: true, message: '请输入触发帧数' }, { type: 'number' as const, min: 1, message: '触发帧数必须大于等于1', trigger: ['input', 'blur'] }],
  cooldownTime: [{ required: true, message: '请输入上报间隔' }, { type: 'number' as const, min: 3, message: '上报间隔必须大于等于3', trigger: ['input', 'blur'] }],
  videoDuration: [{ required: true, message: '请输入告警视频时长' }, { type: 'number' as const, min: 5, max: 20, message: '告警视频时长必须在5到20之间', trigger: ['input', 'blur'] }],
  detectSection: [{ required: true, message: '请输入触发区间' }, { type: 'number' as const, min: 1, max: 20, message: '触发区间必须在1到20之间', trigger: ['input', 'blur'] }],
}

// 是否为编辑模式
const isEditMode = computed(() => !!taskId.value)
const pageTitle = computed(() => isEditMode.value ? '编辑任务' : '新增任务')

// 初始化表单数据
async function initFormData() {
  if (isEditMode.value) {
    try {
      startLoading()
      const [error, res1]: any = await utils.tryit(api.task.getTaskGetTaskDetailId)({
        id: taskId.value,
      })
      if (error || !res1.isSuccess)
        return
      const taskData = res1.data || {}
      taskDetail.value = taskData
      formModel.value = {
        code: taskData.code || '',
        remark: taskData.remark || '',
        channelId: taskData.channelId || '',
        reportAddress: taskData.reportAddress || '',
        frameInterval: 1,
        detectThreshold: 30,
        detectSection: 30,
        videoDuration: 10,
        cooldownTime: 3,
      }

      // 初始化选中的算法ID数组
      if (taskData.taskAlgoResult && Array.isArray(taskData.taskAlgoResult)) {
        selectedAlgoIds.value = taskData.taskAlgoResult.map((algo: API.TaskAlgoResult) => algo.algoId).filter(Boolean)
      }
    }
    catch (error) {
      console.error('获取任务详情失败:', error)
    }
    finally {
      endLoading()
      scheduleCapacity()
    }
  }
  else {
    scheduleCapacity()
  }
}

// 将选中的算法ID转换为 TaskAlgoRequest：参数由 AlgoConfigCards 按
// “人员底座 + 每算法参数”生成（code 与 aidetect 的 parse_task_config 对齐）。
function convertSelectedAlgosToRequest(_algoIds: string[]): API.TaskAlgoRequest[] {
  return (algoConfigRef.value?.collect?.() || []) as API.TaskAlgoRequest[]
}

// 保存任务
async function handleSave() {
  try {
    await validate()
    startLoading()
    // 2026-12-15 (v1.4.72): 保存前按“变更后”的负载预检，超过阈值弹提示但允许继续。
    try {
      const nextCap = await fetchAiCapacity(authStore.rawAccessToken, estimateParams())
      if (nextCap)
        capacity.value = nextCap
      const warn = capacityWarning(nextCap)
      if (warn.level !== 'ok') {
        const go = await new Promise<boolean>((resolve) => {
          window.$dialog.warning({
            title: warn.level === 'critical' ? '保存后预计超过硬件能力' : '保存后接近硬件性能上限',
            content: `${warn.reasons.join('；') || '当前配置已接近硬件性能瓶颈'}。仍可以保存，但运行后可能变卡、掉帧或告警延迟。`,
            positiveText: '仍要保存',
            negativeText: '取消',
            onPositiveClick: () => resolve(true),
            onNegativeClick: () => resolve(false),
            onClose: () => resolve(false),
          })
        })
        if (!go)
          return
      }
    }
    catch {}
    // 任务级时间参数不再由用户编辑：只保留参数配置里的全局上报间隔/视频时长，
    // 其余按生产蓝框倒计时逻辑内部固定。
    try {
      const [e, r]: any = await utils.tryit(api.paramConfig.getParamConfigGetParamConfigPage)({ PageIndex: 1, PageSize: 100 })
      if (!e && r?.isSuccess) {
        const rows = r.data.list || []
        const interval = rows.find((x: any) => x.code === 'AlarmReportIntervalMinutes')
        const duration = rows.find((x: any) => x.code === 'AlarmVideoDurationSeconds')
        if (interval) formModel.value.cooldownTime = Number(interval.paramValue) || 3
        if (duration) formModel.value.videoDuration = Number(duration.paramValue) || 10
      }
    }
    catch {}
    formModel.value.frameInterval = 1
    formModel.value.detectThreshold = 30
    formModel.value.detectSection = 30
    const taskAlgoRequest = convertSelectedAlgosToRequest(selectedAlgoIds.value)
    const fn = isEditMode.value
      ? api.task.putTaskUpdateTask
      : api.task.postTaskAddTask
    const [error, res]: any = await utils.tryit(fn)({
      id: isEditMode.value ? taskId.value : '',
      ...formModel.value,
      channelId: formModel.value.channelId!,
      taskAlgoRequest,
    })
    if (error || !res.isSuccess)
      throw error
    window.$message.success(isEditMode.value ? '任务更新成功' : '任务创建成功')
    if (isEditMode.value)
      void triggerAiTaskReload(taskId.value, authStore.rawAccessToken)
    router.push({ name: 'taskManagement' })
  }
  catch (error) {
    console.error('表单验证失败:', error)
  }
  finally {
    endLoading()
  }
}

// 取消操作
function handleCancel() {
  router.back()
}

// 移除未使用的重置函数
onMounted(async () => {
  utils.tryit(api.algoMode.getAlgoModeGetAlgoModeDropdown)().then(([error, res]) => {
    if (error || !res.isSuccess)
      return
    algoModeList.value = res.data || []
    // AlgoConfigCards 监听 algoModeList 自动重建卡片；任务详情可能先到，
    // 组件内部会按 taskAlgo 合并已保存的参数值。
  }).catch((error) => {
    console.error('获取算法配置列表失败', error)
  })
  utils.tryit(api.channel.getChannelGetChannelDropdown)().then(([error, res]) => {
    if (error || !res.isSuccess)
      return
    channelOpts.value = res.data?.map((item: API.GetChannelDropdownResult) => ({ label: item.name!, value: item.id! })) || []
  }).catch((error) => {
    console.error('获取通道下拉列表失败', error)
  })
  initFormData()
})
</script>

<template>
  <div class="mt-[8px] px-[74px]">
    <CardHeader :title="pageTitle">
      <template #prefix>
        <!-- 返回按钮 -->
        <n-button
          text
          type="primary"
          size="medium"
          class="return-button"
          @click="handleCancel"
        >
          <template #icon>
            <icon-park-outline-return />
          </template>
          返回
        </n-button>
      </template>
      <n-alert
        v-if="capWarn.level !== 'ok'"
        :type="capWarn.level === 'critical' ? 'error' : 'warning'"
        :title="capWarn.level === 'critical' ? '当前配置预计超过设备硬件能力' : '当前配置接近设备硬件能力上限'"
        closable
        class="mb-2"
      >
        {{ capWarn.reasons.join('；') }}。仍可继续保存，但运行后可能变卡、掉帧或告警延迟。
      </n-alert>
      <div v-if="capSummaryText" class="mb-2 text-12px text-gray-500">
        当前设备负载：{{ capSummaryText }}
      </div>
      <n-form
        ref="formRef"
        :model="formModel"
        :rules="rules"
        label-placement="left"
        label-width="130px"
        require-mark-placement="left"
        size="medium"
        class="mt-25px overflow-y-auto"
        :style="{ height: formHeight }"
      >
        <n-grid :cols="4" :x-gap="24" :y-gap="16">
          <!-- 任务编号 -->
          <n-gi :span="2">
            <n-form-item label="任务编号" path="code">
              <n-input
                v-model:value="formModel.code"
                v-trim
                :disabled="isEditMode"
                placeholder="请输入任务编号"
              />
            </n-form-item>
          </n-gi>
          <!-- 任务名称 -->
          <n-gi :span="2">
            <n-form-item label="任务描述" path="remark">
              <n-input
                v-model:value="formModel.remark"
                v-trim
                placeholder="请输入任务名称"
              />
            </n-form-item>
          </n-gi>
          <!-- 视频地址 -->
          <n-gi :span="4">
            <n-form-item label="通道名称" path="channelId">
              <n-select
                v-model:value="formModel.channelId"
                :options="channelOpts"
                placeholder="请选择通道"
              />
            </n-form-item>
          </n-gi>
          <!-- 上报地址 -->
          <n-gi :span="4">
            <n-form-item label="上报地址" path="reportAddress">
              <n-input
                v-model:value="formModel.reportAddress"
                v-trim
                placeholder="请输入上报地址URL"
              />
            </n-form-item>
          </n-gi>
          <!-- 算法配置：人员底座 + 每算法一个专栏（对齐 aibox-model-web） -->
          <n-gi :span="4">
            <CardHeader title="算法配置">
              <div class="mt-[16px]">
                <AlgoConfigCards
                  ref="algoConfigRef"
                  v-model:selected="selectedAlgoIds"
                  :algos="algoModeList"
                  :task-algo="taskDetail?.taskAlgoResult"
                />
              </div>
            </CardHeader>
          </n-gi>
        </n-grid>
      </n-form>
      <!-- 操作按钮 -->
      <div class="mt-8 flex justify-end gap-5">
        <CustomButton class="h-[40px] w-[110px]" @click="handleCancel">
          取消
        </CustomButton>
        <CustomButton
          class="h-[40px] w-[110px]"
          type="warn"
          :loading="loading"
          @click="handleSave"
        >
          {{ isEditMode ? '更新' : '保存' }}
        </CustomButton>
      </div>
    </CardHeader>
  </div>
</template>

<style lang="scss" scoped>
// 返回按钮样式
.return-button {
  font-size: 16px;
  font-weight: 500;

  :deep(.n-button__content) {
    display: flex;
    align-items: center;
    gap: 8px;
  }

  :deep(.n-button__icon) {
    font-size: 18px;
  }

  &:hover {
    color: #409eff !important;
    background-color: rgba(64, 158, 255, 0.1);
    border-radius: 6px;
  }
}

:deep(.n-checkbox) {
  margin: 0;
  padding: 12px;
  border: 1px solid transparent;
  transition: all 0.2s;

  &.n-checkbox--checked {
    border-color: #0c5cffff;
    background-color: rgba(24, 56, 160, 0.1);
  }
}
</style>
