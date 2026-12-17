<script setup lang="ts">
import { onMounted, ref, watch } from 'vue'
import * as echarts from 'echarts'

interface TaskData {
  categories: string[]
  values: number[]
  percentage: number[]
  fullNames?: string[]
  maxValue?: number
}

interface Props {
  title?: string
  data?: TaskData
}

const props = withDefaults(defineProps<Props>(), {
  title: '项目',
  data: () => ({
    categories: [],
    fullNames: [],
    values: [],
    percentage: [],
    maxValue: 0,
  }),
})

const chartRef = ref<HTMLElement>()
let chart: echarts.ECharts | null = null

function updateChart() {
  if (!chart)
    return

  // 2026-12-17 (v1.4.76): 原来的竖柱图 x 轴会把 39 个任务名挤在一起（文字全部重叠、
  // 深灰坐标在深色底上几乎看不见）。改成横向柱状图：Home 只传前 8 个任务 + “其他”，
  // 任务名在左侧截断显示、完整名称/次数/占比放 tooltip，坐标文字统一用浅色。
  const option = {
    grid: { top: 6, right: 18, bottom: 6, left: 6, containLabel: true },
    tooltip: {
      trigger: 'axis',
      axisPointer: { type: 'shadow' },
      backgroundColor: 'rgba(0, 0, 0, 0.85)',
      borderColor: '#1D73FEFF',
      borderWidth: 1,
      textStyle: { color: '#FFFFFF', fontSize: 12 },
      formatter(params: any) {
        const p = Array.isArray(params) ? params[0] : params
        if (!p)
          return ''
        const i = p.dataIndex
        const full = props.data.fullNames?.[i] || p.name || ''
        const pct = Number(props.data.percentage?.[i] ?? 0).toFixed(2)
        return `${full}<br/>告警次数：${p.value ?? 0}<br/>告警占比：${pct}%`
      },
    },
    xAxis: {
      type: 'value',
      min: 0,
      splitNumber: 4,
      axisLabel: { color: '#9AA5BE', fontSize: 11 },
      axisLine: { show: false },
      axisTick: { show: false },
      splitLine: { lineStyle: { color: 'rgba(255,255,255,0.10)', type: 'dashed' } },
    },
    yAxis: {
      type: 'category',
      inverse: true,
      data: props.data.categories,
      axisTick: { show: false },
      axisLine: { lineStyle: { color: 'rgba(255,255,255,0.18)' } },
      axisLabel: {
        color: '#D9E2F5',
        fontSize: 11,
        width: 108,
        overflow: 'truncate',
        ellipsis: '…',
      },
    },
    series: [
      {
        type: 'bar',
        data: props.data.values,
        barWidth: 11,
        itemStyle: {
          color: new echarts.graphic.LinearGradient(0, 0, 1, 0, [
            { offset: 0, color: '#0C5CFF' },
            { offset: 1, color: '#3FA9FF' },
          ]),
          borderRadius: [0, 3, 3, 0],
        },
        label: { show: false },
      },
    ],
  }
  chart.setOption(option)
}

onMounted(() => {
  if (!chartRef.value)
    return

  chart = echarts.init(chartRef.value)
  updateChart()

  // 监听数据变化并更新图表
  watch(() => props.data, updateChart, { deep: true })
})

// 暴露更新方法给父组件
defineExpose({
  updateChart,
})
</script>

<template>
  <div ref="chartRef" class="h-[216px] w-[370px] pt-[10px]" />
</template>

<style scoped>
.task-chart {
  height: 216px;
}
</style>
