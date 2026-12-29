<script setup lang="tsx">
import { h } from 'vue'
import { useAutofitDrawer, useLoading, useNaiveForm } from '@/hooks'
import DrawerHeader from '@/components/common/DrawerHeader.vue'
import { useAppStore } from '@/store'
import { useAuthStore } from '@/store/auth'
import { uploadAiMedia } from '@/services/aiTask'

interface Props {
  visible: boolean
  id: string | null
}

interface Emits {
  (e: 'update:visible', visible: boolean): void
  (e: 'refresh'): void
}

const props = withDefaults(defineProps<Props>(), {
  visible: false,
  id: null,
})

const emit = defineEmits<Emits>()

// 使用autofit适配hooks
const { drawerWidth, onDrawerVisible } = useAutofitDrawer(730)
const { loading, startLoading, endLoading } = useLoading(false)
const appStore = useAppStore()
const authStore = useAuthStore()

const formModel = ref<API.UpdateChannelRequest>({
  name: '',
  id: '',
  protocolType: 0,
  address: '',
  code: '',
  remark: '',
})

const modalVisible = computed({
  get() {
    return props.visible
  },
  set(visible) {
    closeModal(visible)
  },
})

const rules = computed(() => ({
  name: [
    { required: true, message: '请输入通道名称' },
    { message: '名称不超过20个字符', trigger: ['input', 'blur'], max: 20 },
  ],
  code: [
    { required: true, message: '请输入相机编号' },
    { message: '相机编号不超过50个字符', trigger: ['input', 'blur'], max: 50 },
  ],
  remark: [
    { required: true, message: '请输入监控描述' },
    { message: '描述不超过100个字符', trigger: ['input', 'blur'], max: 100 },
  ],
  protocolType: [{ required: true, message: '请选择探测协议' }],
  address: [
    { required: true, message: isGcloud.value ? '请输入视频code' : '请输入视频地址' },
    { message: 'URL不超过255个字符', trigger: ['input', 'blur'], max: 255 },
  ],
}))

const { formRef, validate } = useNaiveForm()

function closeModal(visible = false) {
  emit('update:visible', visible)
}

async function onSave() {
  try {
    await validate()
    startLoading()
    // The backend rejects a duplicate channel name with a raw 500. Resolve it
    // before saving so the operator gets a usable unique name instead of
    // "服务器错误，请重试".
    if (!formModel.value.id) {
      const [listErr, listRes]: any = await utils.tryit(
        api.channel.getChannelGetChannelsPage,
      )({ PageIndex: 1, PageSize: 500 })
      if (!listErr && listRes?.isSuccess) {
        const channels = listRes.data?.list || []
        const names = new Set(channels.map((c: any) => c.name))
        if (names.has(formModel.value.name)) {
          const base = formModel.value.name
          let n = 2
          while (names.has(`${base}_${n}`))
            n++
          formModel.value.name = `${base}_${n}`
          window.$message.warning(`通道名称已存在，已自动改为 ${formModel.value.name}`)
        }
      }
    }
    const fn = formModel.value.id
      ? api.channel.putChannelUpdateChannel
      : api.channel.postChannelAddChannel
    // The backend protocol enum only accepts 0..5.  MP4 and the group security
    // cloud platform are frontend-only options; persist them as "手动填写" (0)
    // and let the address prefix (file path / gcloud://<code>) identify the
    // source.
    const payload: any = { ...formModel.value }
    if (Number(payload.protocolType) === 99 || Number(payload.protocolType) === 98)
      payload.protocolType = 0
    const [error, res]: any = await utils.tryit(fn)(payload)
    if (error || !res.isSuccess)
      throw error
    closeModal()
    emit('refresh')
    window.$message.success(formModel.value.id ? '编辑成功' : '新增成功')
  }
  catch (error) {
    console.error('表单验证失败:', error)
  }
  finally {
    endLoading()
  }
}

/**
 * 编辑详情查询
 */
async function loadDetail() {
  if (props.id) {
    startLoading()
    const [error, res]: any = await utils.tryit(api.channel.getChannelGetChannelDetailId)({
      id: props.id,
    })
    endLoading()
    if (error || !res.isSuccess)
      return
    formModel.value = { ...res.data, appType: res.data.appType } as any
    if (/\.mp4(?:$|\?)/i.test(formModel.value.address || ''))
      formModel.value.protocolType = 99 as any
    if ((formModel.value.address || '').startsWith('gcloud://'))
      formModel.value.protocolType = 98 as any
  }
}

// 获取协议类型选项；MP4 是本地测试视频，固定值 99（后端只存储）。
// 集团安全云平台只填视频code，固定值 98（后端存 0 + gcloud://code 地址）。
const protocalTypeOptions = computed(() => {
  const options = [...(appStore.protocolTypeEnum || [])]
  if (!options.some((x: any) => Number(x.value) === 99)) {
    options.push({
      label: 'MP4',
      value: 99,
      remark: '本地视频循环播放（不上报告警）',
    })
  }
  if (!options.some((x: any) => Number(x.value) === 98)) {
    options.push({
      label: '集团安全云平台',
      value: 98,
      remark: '填入集团监控的视频code（如 11000000021322004804），自动获取视频流',
    })
  }
  return options
})

const isMp4 = computed(() => Number(formModel.value.protocolType) === 99)
const isGcloud = computed(() => Number(formModel.value.protocolType) === 98)
// The operator only enters the video code; the stored address carries it as
// gcloud://<code> (protocolType 0 on the backend, like MP4).
const gcloudCode = computed({
  get: () => (formModel.value.address || '').replace(/^gcloud:\/\//, ''),
  set: (v: string) => {
    const code = (v || '').trim()
    formModel.value.address = code ? `gcloud://${code}` : ''
  },
})
const uploading = ref(false)

// Switching to/away from the group cloud platform must not keep the previous
// protocol's address (an rtsp URL would be saved as the video code).
watch(() => formModel.value.protocolType, (v, old) => {
  const addr = formModel.value.address || ''
  if (Number(v) === 98 && !addr.startsWith('gcloud://'))
    formModel.value.address = ''
  if (Number(old) === 98 && Number(v) !== 98 && addr.startsWith('gcloud://'))
    formModel.value.address = ''
})

async function uploadFile({ file, onFinish, onError }: any) {
  const raw = file?.file
  if (!raw)
    return
  uploading.value = true
  try {
    const path = await uploadAiMedia(raw, authStore.rawAccessToken)
    formModel.value.address = path
    onFinish()
    window.$message.success('视频上传成功')
  }
  catch (e: any) {
    onError()
    window.$message.error(e?.message || '视频上传失败')
  }
  finally {
    uploading.value = false
  }
}

// 初始化系统字典
onMounted(async () => {
  await appStore.loadSystemDict()
})

watch(
  () => props.visible,
  (newValue) => {
    if (!newValue) {
      formModel.value = {
        name: '',
        id: '',
        protocolType: 0,
        address: '',
        code: '',
        remark: '',
      }
    }
    else {
      loadDetail()
    }
    // 使用hooks提供的方法处理抽屉显示时的宽度更新
    onDrawerVisible(newValue)
  },
)
</script>

<template>
  <n-drawer
    v-model:show="modalVisible"
    :width="drawerWidth"
    placement="right"
    :mask-closable="false"
    to="#app"
  >
    <n-drawer-content>
      <DrawerHeader class="pb-[30px]" :title="`${formModel.id ? '编辑' : '新增'}`" />
      <n-form
        ref="formRef"
        :rules="rules"
        label-placement="left"
        :model="formModel"
        label-align="right"
        :label-width="80"
        class="flex-1"
        :loading="loading"
      >
        <n-grid :cols="1" :y-gap="16">
          <n-form-item-grid-item label="通道名称" path="name">
            <n-input
              v-model:value="formModel.name"
              v-trim
              placeholder="请输入通道名称"
            />
          </n-form-item-grid-item>
          <n-form-item-grid-item label="相机编号" path="code">
            <n-input
              v-model:value="formModel.code"
              v-trim
              placeholder="请输入相机编号"
              :disabled="!!formModel.id"
            />
          </n-form-item-grid-item>

          <n-form-item-grid-item label="监控描述" path="remark">
            <n-input
              v-model:value="formModel.remark"
              v-trim
              placeholder="请输入监控描述" type="textarea"
              rows="4"
            />
          </n-form-item-grid-item>

          <n-form-item-grid-item label="探测协议" path="protocolType">
            <n-select
              v-model:value="formModel.protocolType"
              :options="protocalTypeOptions"
              placeholder="请选择探测协议"
              :render-label="(option: any) => `${option.label} - ${option.remark}`"
              :render-tag="({ option }: any) => h('span', option.label)"
            />
          </n-form-item-grid-item>

          <n-form-item-grid-item :label="isMp4 ? 'MP4 视频' : isGcloud ? '视频code' : '视频地址'" path="address">
            <div v-if="isMp4" class="w-full">
              <n-upload
                :show-file-list="false"
                :custom-request="uploadFile"
                accept="video/mp4"
                action="#"
              >
                <n-button :loading="uploading" type="primary" ghost>
                  选择并上传 MP4
                </n-button>
              </n-upload>
              <div v-if="formModel.address" class="mt-2 break-all text-12px text-[#8aa4c8]">
                {{ formModel.address }}
              </div>
              <div class="mt-1 text-12px text-[#8aa4c8]">
                完成后任务通道循环播放该视频，检测照常运行，但不会上传告警事件。
              </div>
            </div>
            <div v-else-if="isGcloud" class="w-full">
              <n-input
                v-model:value="gcloudCode"
                v-trim
                placeholder="请输入集团监控的视频code，例如 11000000021322004804"
                maxlength="64"
                show-count
              />
              <div class="mt-1 text-12px text-[#8aa4c8]">
                只填视频code（海康监控清单「集团监控的code」列）；保存为 gcloud://&lt;code&gt;，
                由集团安全云平台按 code 获取主码流地址。
              </div>
            </div>
            <n-input
              v-else
              v-model:value="formModel.address"
              v-trim
              placeholder="请输入视频地址"
            />
          </n-form-item-grid-item>
        </n-grid>
      </n-form>
      <n-space justify="end" class="mt-[20px]">
        <custom-button class="h-[40px] w-[110px]" @click="closeModal()">
          取消
        </custom-button>
        <custom-button class="h-[40px] w-[110px]" type="success" @click="onSave">
          保存
        </custom-button>
      </n-space>
    </n-drawer-content>
  </n-drawer>
</template>

<style scoped>
/* 去掉drawer头部的border-bottom */
:deep(.n-drawer-content .n-drawer-content__header) {
  border-bottom: none !important;
  padding-bottom: 0 !important;
}

/* 调整drawer内容的间距 */
:deep(.n-drawer-content .n-drawer-content__body) {
  padding-top: 0 !important;
}

:deep(.n-drawer-body-content-wrapper) {
  display: flex;
  flex-direction: column;
  justify-content: space-between;
  padding: 85px 70px 120px 50px !important;
}
</style>
