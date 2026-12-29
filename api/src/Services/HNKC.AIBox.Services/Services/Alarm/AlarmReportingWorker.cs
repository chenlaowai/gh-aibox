using HNKC.AIBox.Entities;
using HNKC.AIBox.Enums;
using Microsoft.AspNetCore.Hosting;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;
using SqlSugar;
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

namespace HNKC.AIBox.Services
{
    /// <summary>
    /// 告警上报告警后台服务（兼容生产盒子 AlarmUploader / DefaultReporter / UploadVideoWarningData）
    /// 流程：先上传视频(全局参数 ServiceUpload，multipart → VideoId)，再向任务上报地址 POST 生产格式告警报文
    /// （标注图 Base64 + VideoFile=VideoId + 类型码/媒体名/时间等）。
    /// </summary>
    public class AlarmReportingWorker : BackgroundService
    {
        private static readonly TimeSpan RequestTimeout = TimeSpan.FromSeconds(90);

        // 生产盒子 DefaultReporter 的 Key 使用 PascalCase，接收端(ASP.NET)大小写不敏感；
        // 这里按生产报文保持 PascalCase。
        private static readonly HashSet<string> ProductionAlarmTypes = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            "NoHelmet", "NoVest", "Smoking", "Calling", "Playing", "PeopleGather", "BoatNoLifeJacket", "NoSuit"
        };

        private readonly IServiceScopeFactory _serviceScopeFactory;
        private readonly ILogger<AlarmReportingWorker> _logger;
        private readonly IConfiguration _configuration;

        public AlarmReportingWorker(
            IServiceScopeFactory serviceScopeFactory,
            ILogger<AlarmReportingWorker> logger,
            IConfiguration configuration)
        {
            _serviceScopeFactory = serviceScopeFactory;
            _logger = logger;
            _configuration = configuration;
        }

        protected override async Task ExecuteAsync(CancellationToken stoppingToken)
        {
            _logger.LogInformation("AlarmReportingWorker starting.");

            while (!stoppingToken.IsCancellationRequested)
            {
                try
                {
                    await ProcessAlarmsAsync(stoppingToken);
                }
                catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
                {
                    break;
                }
                catch (Exception ex)
                {
                    _logger.LogError(ex, "Error processing alarms.");
                }

                try
                {
                    await Task.Delay(5000, stoppingToken);
                }
                catch (OperationCanceledException)
                {
                    break;
                }
            }
        }

        private async Task ProcessAlarmsAsync(CancellationToken stoppingToken)
        {
            using var scope = _serviceScopeFactory.CreateScope();
            var sqlSugar = scope.ServiceProvider.GetRequiredService<ISqlSugarClient>();
            var httpClientFactory = scope.ServiceProvider.GetRequiredService<IHttpClientFactory>();
            var env = scope.ServiceProvider.GetRequiredService<IWebHostEnvironment>();

            // 1. 读取参数
            var configDelay = await sqlSugar.Queryable<Tb_Param_Config>()
                .FirstAsync(p => p.Code == SysConfCode.AlarmReportDelaySeconds, stoppingToken);
            var configRetry = await sqlSugar.Queryable<Tb_Param_Config>()
                .FirstAsync(p => p.Code == SysConfCode.AlarmReportRetryIntervalSeconds, stoppingToken);
            var configServiceUpload = await sqlSugar.Queryable<Tb_Param_Config>()
                .FirstAsync(p => p.Code == SysConfCode.ServiceUpload && !p.IsDelete, stoppingToken);

            int delaySeconds = 0;
            int retrySeconds = 60;
            if (configDelay != null && int.TryParse(configDelay.ParamValue, out int d)) delaySeconds = Math.Max(0, d);
            if (configRetry != null && int.TryParse(configRetry.ParamValue, out int r)) retrySeconds = Math.Max(1, r);
            string serviceUpload = configServiceUpload?.ParamValue?.Trim() ?? string.Empty;

            var now = DateTime.Now;
            var pendingCutoff = now.AddSeconds(-delaySeconds);
            var retryCutoff = now.AddSeconds(-retrySeconds);

            // 2. 查询待上报/待重试告警（只处理配置了上报地址的任务告警）
            var alarms = await sqlSugar.Queryable<Tb_Alarm>()
                .Where(a => !a.IsDelete && !string.IsNullOrEmpty(a.ReportAddress))
                .Where(a => (a.ReportStatus == ReportStatusEnum.Pending && a.AlarmTime <= pendingCutoff) ||
                            (a.ReportStatus == ReportStatusEnum.Failed && a.Modified <= retryCutoff))
                .OrderBy(a => a.AlarmTime)
                .Take(10)
                .ToListAsync(stoppingToken);

            if (alarms.Count == 0) return;

            using var client = httpClientFactory.CreateClient();
            client.Timeout = RequestTimeout;

            string boardId = ResolveBoardId();
            string boardIp = ResolveBoardIp();

            foreach (var alarm in alarms)
            {
                if (stoppingToken.IsCancellationRequested) break;

                bool success = false;
                bool cancelled = false;
                bool skipped = false;
                string failureReason = null;
                string taskName = null;
                string aiType = null;

                try
                {
                    var task = await sqlSugar.Queryable<Tb_Task>().FirstAsync(t => t.Id == alarm.TaskId, stoppingToken);
                    var channel = await sqlSugar.Queryable<Tb_Channel>().FirstAsync(c => c.Id == alarm.ChannelId, stoppingToken);
                    var type = await sqlSugar.Queryable<Tb_Alarm_Type>().FirstAsync(t => t.Id == alarm.TypeId, stoppingToken);

                    taskName = task == null
                        ? null
                        : (string.IsNullOrWhiteSpace(task.Code) ? task.Remark : task.Code);

                    if (task == null)
                    {
                        failureReason = "任务不存在";
                    }
                    else if (string.IsNullOrWhiteSpace(task.ReportAddress))
                    {
                        // 任务配置的上报地址为空：按“只记录到告警预览、不外部上报”处理。
                        // 同时清掉告警行上历史遗留的 report_address，避免清空任务地址后旧待上报告警继续外发。
                        skipped = true;
                        alarm.ReportAddress = string.Empty;
                        alarm.Modified = DateTime.Now;
                        await sqlSugar.Updateable(alarm)
                            .UpdateColumns(a => new { a.ReportAddress, a.Modified })
                            .ExecuteCommandAsync(stoppingToken);
                        _logger.LogInformation(
                            "Alarm {AlarmId} skipped: task report address is empty; stale alarm report address cleared.",
                            alarm.Id);
                    }
                    else if (channel == null)
                    {
                        failureReason = "通道不存在";
                    }
                    else if (type == null)
                    {
                        failureReason = "告警类别不存在";
                    }
                    else if (!IsHttpUrl(task.ReportAddress, out var reportUri))
                    {
                        failureReason = $"任务上报地址不是有效的HTTP(S)URL: {task.ReportAddress}";
                    }
                    else
                    {
                        string mediaName = ResolveMediaName(channel);
                        aiType = ResolveAiType(type);

                        if (string.IsNullOrWhiteSpace(mediaName))
                        {
                            failureReason = "无法解析媒体通道名(Media.MediaName)";
                        }
                        else if (string.IsNullOrWhiteSpace(aiType))
                        {
                            failureReason = $"无法映射生产告警类型码(Result.Type): {type.Code}";
                        }
                        else
                        {
                            // 2.1 先上传视频（若之前已上传成功并持久化了 VideoId，则直接复用）
                            string videoId = alarm.VideoId;
                            // v1.4.79 起 AI 无视频时用 "no-video.mp4" 相对标记（不存在该文件），
                            // 它不是可上传视频，应与空路径一样按“无视频”继续上报告警。
                            bool hasVideo = !string.IsNullOrWhiteSpace(alarm.VideoPath) &&
                                            !string.Equals(alarm.VideoPath.Trim(), "no-video.mp4", StringComparison.OrdinalIgnoreCase);
                            if (hasVideo && string.IsNullOrWhiteSpace(videoId))
                            {
                                string videoPath = GetPhysicalPath(env, alarm.VideoPath);
                                if (string.IsNullOrWhiteSpace(videoPath) || !File.Exists(videoPath))
                                {
                                    failureReason = $"告警视频不存在: {alarm.VideoPath}";
                                }
                                else if (!IsHttpUrl(serviceUpload, out var serviceUploadUri))
                                {
                                    failureReason = "文件服务器 HTTP 地址(ServiceUpload)未配置或格式不正确";
                                }
                                else
                                {
                                    var (ok, uploadedVideoId, error) = await UploadVideoAsync(
                                        client, serviceUploadUri, alarm, taskName, boardId, boardIp, videoPath, stoppingToken);
                                    if (!ok)
                                    {
                                        failureReason = error;
                                    }
                                    else
                                    {
                                        videoId = uploadedVideoId;
                                        alarm.VideoId = uploadedVideoId;
                                        _logger.LogInformation(
                                            "Alarm {AlarmId} video uploaded successfully. videoId={VideoId}",
                                            alarm.Id, uploadedVideoId);
                                    }
                                }
                            }

                            // 2.2 读取标注图并组装/上报告警报文
                            if (failureReason == null)
                            {
                                string imageBase64 = null;
                                if (!string.IsNullOrWhiteSpace(alarm.ImgPath))
                                {
                                    string imgPath = GetPhysicalPath(env, alarm.ImgPath);
                                    if (string.IsNullOrWhiteSpace(imgPath) || !File.Exists(imgPath))
                                    {
                                        failureReason = $"告警图片不存在: {alarm.ImgPath}";
                                    }
                                    else
                                    {
                                        var imageBytes = await File.ReadAllBytesAsync(imgPath, stoppingToken);
                                        imageBase64 = Convert.ToBase64String(imageBytes);
                                    }
                                }

                                if (failureReason == null)
                                {
                                    var payload = BuildAlarmPayload(
                                        alarm, task, channel, type, taskName, mediaName, aiType,
                                        videoId, imageBase64, boardId, boardIp);
                                    string json = payload.ToString(Formatting.None);

                                    using var content = new StringContent(json, Encoding.UTF8, "application/json");
                                    content.Headers.TryAddWithoutValidation("Accept", "application/json");

                                    var (ok, error) = await PostAlarmAsync(client, reportUri, content, stoppingToken);
                                    if (ok)
                                    {
                                        success = true;
                                    }
                                    else
                                    {
                                        failureReason = error;
                                    }
                                }
                            }
                        }
                    }
                }
                catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
                {
                    cancelled = true;
                }
                catch (Exception ex)
                {
                    failureReason = ex.Message;
                    _logger.LogError(ex, "Alarm {AlarmId} report exception.", alarm.Id);
                }
                finally
                {
                    if (!cancelled && !skipped)
                    {
                        alarm.ReportStatus = success ? ReportStatusEnum.Success : ReportStatusEnum.Failed;
                        alarm.Modified = DateTime.Now;
                        try
                        {
                            await sqlSugar.Updateable(alarm)
                                .UpdateColumns(a => new { a.ReportStatus, a.Modified, a.VideoId })
                                .ExecuteCommandAsync();
                        }
                        catch (Exception ex)
                        {
                            _logger.LogError(ex, "Alarm {AlarmId} update report status failed.", alarm.Id);
                        }
                    }
                }

                if (cancelled) break;
                if (skipped) continue;

                if (success)
                {
                    _logger.LogInformation(
                        "Alarm {AlarmId} reported successfully. task={TaskSession} type={AiType} videoId={VideoId}",
                        alarm.Id, taskName, aiType, alarm.VideoId);
                }
                else
                {
                    _logger.LogWarning(
                        "Alarm {AlarmId} report failed: {Reason}. task={TaskSession}",
                        alarm.Id, failureReason, taskName);
                }
            }
        }

        /// <summary>
        /// 上传告警视频。字段与生产盒子 UploadJob 一致：
        /// TaskSession/BoardId/BoardIp/GBTaskChnId/SipBTaskChnId/UniqueId/GBDeviceId + video 文件。
        /// 成功条件：HTTP 200、响应为 JSON、Result.Code == 0、VideoId 非空。
        /// </summary>
        private async Task<(bool ok, string videoId, string error)> UploadVideoAsync(
            HttpClient client,
            Uri serviceUploadUri,
            Tb_Alarm alarm,
            string taskName,
            string boardId,
            string boardIp,
            string videoPath,
            CancellationToken stoppingToken)
        {
            try
            {
                using var form = new MultipartFormDataContent();
                form.Add(new StringContent(taskName ?? string.Empty), "TaskSession");
                form.Add(new StringContent(boardId ?? string.Empty), "BoardId");
                form.Add(new StringContent(boardIp ?? string.Empty), "BoardIp");
                form.Add(new StringContent(string.Empty), "GBTaskChnId");
                form.Add(new StringContent(string.Empty), "SipBTaskChnId");
                form.Add(new StringContent("ALARM_" + alarm.Id.ToUpperInvariant()), "UniqueId");
                form.Add(new StringContent(string.Empty), "GBDeviceId");

                await using var fs = new FileStream(videoPath, FileMode.Open, FileAccess.Read, FileShare.Read, 81920, true);
                using var fileContent = new StreamContent(fs);
                fileContent.Headers.ContentType = new MediaTypeHeaderValue("video/mp4");
                form.Add(fileContent, "video", Path.GetFileName(videoPath));

                using var response = await client.PostAsync(serviceUploadUri, form, stoppingToken);
                string body = await response.Content.ReadAsStringAsync(stoppingToken);
                int statusCode = (int)response.StatusCode;

                if (statusCode != 200)
                {
                    return (false, null, $"视频上传HTTP状态码 {statusCode}: {Truncate(body)}");
                }

                var parsed = ParseResponse(body);
                if (!parsed.IsJson)
                {
                    return (false, null, "视频上传响应解析失败: " + Truncate(body));
                }
                if (parsed.HasCode && parsed.Code != 0)
                {
                    return (false, null, $"视频上传失败 code={parsed.Code} desc={parsed.Desc}");
                }
                if (string.IsNullOrWhiteSpace(parsed.VideoId))
                {
                    return (false, null, "视频上传响应中未设置 VideoId");
                }

                return (true, parsed.VideoId, null);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                throw;
            }
            catch (Exception ex)
            {
                return (false, null, "视频上传异常: " + ex.Message);
            }
        }

        /// <summary>
        /// 生产自带告警上报接口：HTTP 200 且（响应非 JSON 或 Result.Code == 0）视为成功。
        /// </summary>
        private async Task<(bool ok, string error)> PostAlarmAsync(
            HttpClient client,
            Uri reportUri,
            HttpContent content,
            CancellationToken stoppingToken)
        {
            try
            {
                using var response = await client.PostAsync(reportUri, content, stoppingToken);
                string body = await response.Content.ReadAsStringAsync(stoppingToken);
                int statusCode = (int)response.StatusCode;

                if (statusCode != 200)
                {
                    return (false, $"告警上报HTTP状态码 {statusCode}: {Truncate(body)}");
                }

                var parsed = ParseResponse(body);
                if (parsed.IsJson && parsed.HasCode && parsed.Code != 0)
                {
                    return (false, $"告警上报失败 code={parsed.Code} desc={parsed.Desc}");
                }
                return (true, null);
            }
            catch (OperationCanceledException) when (stoppingToken.IsCancellationRequested)
            {
                throw;
            }
            catch (Exception ex)
            {
                return (false, "告警上报异常: " + ex.Message);
            }
        }

        private JObject BuildAlarmPayload(
            Tb_Alarm alarm,
            Tb_Task task,
            Tb_Channel channel,
            Tb_Alarm_Type type,
            string taskName,
            string mediaName,
            string aiType,
            string videoId,
            string imageBase64,
            string boardId,
            string boardIp)
        {
            string alarmId = alarm.Id.ToUpperInvariant();
            string uniqueId = "ALARM_" + alarmId;
            string time = alarm.AlarmTime.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture);
            long timeStamp = new DateTimeOffset(alarm.AlarmTime).ToUnixTimeMilliseconds() * 1000L;
            string localLabeledPath = string.IsNullOrEmpty(alarm.ImgPath)
                ? string.Empty
                : $"Images/DAY_{alarm.AlarmTime:yyyyMMdd}/IMAGE_{alarmId}_{aiType}_labeled.jpg";

            var payload = new JObject
            {
                ["Addition"] = JValue.CreateNull(),
                ["AlarmId"] = alarmId,
                ["AudioFile"] = string.Empty,
                ["BoardId"] = boardId,
                ["BoardIp"] = boardIp,
                ["DataId"] = 0,
                ["GBDeviceId"] = string.Empty,
                ["GBTaskChnId"] = string.Empty,
                ["GPS"] = new JObject
                {
                    ["angleCourse"] = 0,
                    ["available"] = false,
                    ["kSpeed"] = 0,
                    ["latitude"] = 0,
                    ["latitudeType"] = "N",
                    ["longitude"] = 0,
                    ["longitudeType"] = "W",
                    ["nSpeed"] = 0,
                    ["utc"] = string.Empty
                },
                ["Id"] = 0,
                ["LocalLabeledPath"] = localLabeledPath,
                ["LocalRawPath"] = string.Empty,
                ["Media"] = new JObject
                {
                    ["GBTransport"] = false,
                    ["MediaDesc"] = channel.Name ?? string.Empty,
                    ["MediaHeight"] = 0,
                    ["MediaName"] = mediaName,
                    ["MediaUrl"] = channel.Address ?? string.Empty,
                    ["MediaWidth"] = 0,
                    ["Params"] = new JArray(),
                    ["RtspTransport"] = false
                },
                ["Result"] = new JObject
                {
                    ["Cropped"] = false,
                    ["Description"] = type.Code ?? string.Empty,
                    ["ExtraObjects"] = new JArray(),
                    ["Properties"] = new JArray(),
                    ["RegType"] = "Rectangle",
                    ["Regions"] = new JArray(),
                    ["RelativeBox"] = new JArray(),
                    ["Type"] = aiType
                },
                ["SensorData"] = new JArray(),
                ["SipBTaskChnId"] = string.Empty,
                ["Summary"] = aiType,
                ["TaskDesc"] = taskName ?? string.Empty,
                ["TaskSession"] = taskName ?? string.Empty,
                ["Time"] = time,
                ["TimeStamp"] = timeStamp,
                ["Type"] = 0,
                ["UniqueId"] = uniqueId,
                ["VideoFile"] = videoId ?? string.Empty
            };

            if (!string.IsNullOrEmpty(imageBase64))
            {
                payload["ImageDataLabeled"] = imageBase64;
            }

            return payload;
        }

        private string GetPhysicalPath(IWebHostEnvironment env, string path)
        {
            if (string.IsNullOrWhiteSpace(path)) return null;
            if (Path.IsPathRooted(path)) return path;
            string normalized = path.Replace('\\', '/').TrimStart('/');
            string root = string.IsNullOrWhiteSpace(env.WebRootPath)
                ? Path.Combine(env.ContentRootPath ?? string.Empty, "wwwroot")
                : env.WebRootPath;
            return Path.Combine(root, normalized.Replace('/', Path.DirectorySeparatorChar));
        }

        /// <summary>
        /// 生产盒子 MediaName 对应 ISC/gcloud 平台设备编码（接收端要求等于 tb_video_device.code）：
        /// - isc://...?cameraIndexCode=xxx → xxx（生产例子 MediaName 即 cameraIndexCode）
        /// - gcloud://xxx → xxx
        /// - 其他（rtsp 等）回退通道编码 tb_channel.code
        /// </summary>
        private static string ResolveMediaName(Tb_Channel channel)
        {
            string address = channel?.Address ?? string.Empty;

            int q = address.IndexOf('?');
            if (q >= 0)
            {
                string query = address[(q + 1)..];
                int hash = query.IndexOf('#');
                if (hash >= 0) query = query[..hash];
                foreach (var pair in query.Split('&', StringSplitOptions.RemoveEmptyEntries))
                {
                    int eq = pair.IndexOf('=');
                    if (eq <= 0) continue;
                    string key = Uri.UnescapeDataString(pair[..eq]);
                    if (!string.Equals(key, "cameraIndexCode", StringComparison.OrdinalIgnoreCase)) continue;
                    string value = Uri.UnescapeDataString(pair[(eq + 1)..]);
                    if (!string.IsNullOrWhiteSpace(value)) return value.Trim();
                }
            }

            if (address.StartsWith("gcloud://", StringComparison.OrdinalIgnoreCase))
            {
                string code = address["gcloud://".Length..];
                int end = code.IndexOfAny(new[] { '/', '?', '#' });
                if (end >= 0) code = code[..end];
                code = Uri.UnescapeDataString(code.Trim());
                if (!string.IsNullOrWhiteSpace(code)) return code;
            }

            // 本地转流测试源：rtsp://<host>:<port>/live/<设备码>_<流号>
            // 这类通道的 tb_channel.code 是应用内部测试编码，平台 tb_video_device.code
            // 实际是路径里的设备码（与 gcloud://<设备码> 的通道编码一致，如 测试_1 → 11000000021322002057）。
            if (address.StartsWith("rtsp://", StringComparison.OrdinalIgnoreCase) &&
                Uri.TryCreate(address, UriKind.Absolute, out var rtspUri))
            {
                string path = rtspUri.AbsolutePath ?? string.Empty;
                const string marker = "/live/";
                int markerIndex = path.IndexOf(marker, StringComparison.OrdinalIgnoreCase);
                if (markerIndex >= 0)
                {
                    string tail = path[(markerIndex + marker.Length)..].Trim('/');
                    int slash = tail.IndexOf('/');
                    if (slash >= 0) tail = tail[..slash];
                    int underscore = tail.LastIndexOf('_');
                    if (underscore > 0)
                    {
                        string deviceCode = tail[..underscore];
                        string streamNo = tail[(underscore + 1)..];
                        if (deviceCode.Length >= 16 && deviceCode.All(char.IsDigit) &&
                            streamNo.Length > 0 && streamNo.All(char.IsDigit))
                        {
                            return deviceCode;
                        }
                    }
                }
            }

            return string.IsNullOrWhiteSpace(channel?.Code) ? null : channel.Code.Trim();
        }

        /// <summary>
        /// 我方告警类别（中文 code）映射到生产接收端 ai_type（tb_warning_type_ai_type.ai_type）。
        /// </summary>
        private static string ResolveAiType(Tb_Alarm_Type type)
        {
            string code = (type?.Code ?? string.Empty).Trim();
            if (code.Length == 0) return null;

            // 已是生产类型码（历史数据/人工维护）
            if (ProductionAlarmTypes.Contains(code))
            {
                return ProductionAlarmTypes.First(x => string.Equals(x, code, StringComparison.OrdinalIgnoreCase));
            }

            if (code.Contains("安全帽")) return "NoHelmet";
            if (code.Contains("救生衣")) return "BoatNoLifeJacket";
            if (code.Contains("反光衣") || code.Contains("反光服")) return "NoVest";
            // 组合类别先于“电话/抽烟”单独判断，默认按 Smoking 上报
            if (code.Contains("抽烟") && code.Contains("电话")) return "Smoking";
            if (code.Contains("抽烟") || code.Contains("吸烟")) return "Smoking";
            if (code.Contains("电话")) return "Calling";
            if (code.Contains("手机")) return "Playing";
            if (code.Contains("聚集")) return "PeopleGather";
            if (code.Contains("工作服") || code.Contains("工装") || code.Contains("工服") || code.Contains("制服")) return "NoSuit";
            return null;
        }

        private static bool IsHttpUrl(string value, out Uri uri)
        {
            uri = null;
            if (string.IsNullOrWhiteSpace(value)) return false;
            if (!Uri.TryCreate(value.Trim(), UriKind.Absolute, out var parsed)) return false;
            if (parsed.Scheme != Uri.UriSchemeHttp && parsed.Scheme != Uri.UriSchemeHttps) return false;
            if (string.IsNullOrWhiteSpace(parsed.Host)) return false;
            uri = parsed;
            return true;
        }

        private static (bool IsJson, bool HasCode, int Code, string Desc, string VideoId) ParseResponse(string body)
        {
            if (string.IsNullOrWhiteSpace(body)) return (false, false, 0, null, null);
            try
            {
                var root = JObject.Parse(body);
                bool hasCode = false;
                int code = 0;
                string desc = null;
                string videoId = GetProperty(root, "videoId")?.ToString();

                if (GetProperty(root, "result") is JObject result)
                {
                    var codeToken = GetProperty(result, "code");
                    if (codeToken != null && int.TryParse(codeToken.ToString(), out int parsedCode))
                    {
                        hasCode = true;
                        code = parsedCode;
                    }
                    desc = GetProperty(result, "desc")?.ToString();
                }

                return (true, hasCode, code, desc, videoId);
            }
            catch
            {
                return (false, false, 0, null, null);
            }
        }

        private static JToken GetProperty(JObject obj, string name)
        {
            return obj.Properties()
                .FirstOrDefault(p => string.Equals(p.Name, name, StringComparison.OrdinalIgnoreCase))
                ?.Value;
        }

        private static string Truncate(string value)
        {
            if (string.IsNullOrEmpty(value)) return string.Empty;
            return value.Length <= 300 ? value : value[..300] + "...";
        }

        private string ResolveBoardId()
        {
            string configured = _configuration["AlarmReport:BoardId"] ?? Environment.GetEnvironmentVariable("BOARD_ID");
            if (!string.IsNullOrWhiteSpace(configured)) return configured.Trim();
            try
            {
                if (File.Exists("/etc/machine-id"))
                {
                    string machineId = File.ReadAllText("/etc/machine-id").Trim();
                    if (machineId.Length > 0) return "AIBOX-" + machineId.ToUpperInvariant();
                }
            }
            catch
            {
                // ignore
            }
            return "AIBOX-" + Environment.MachineName;
        }

        private string ResolveBoardIp()
        {
            string baseUrl = _configuration["AITask:BaseUrl"];
            if (Uri.TryCreate(baseUrl, UriKind.Absolute, out var baseUri) && !string.IsNullOrWhiteSpace(baseUri.Host))
            {
                return baseUri.Host;
            }
            string configured = _configuration["AlarmReport:BoardIp"] ?? Environment.GetEnvironmentVariable("BOARD_IP");
            if (!string.IsNullOrWhiteSpace(configured)) return configured.Trim();
            try
            {
                foreach (var ip in Dns.GetHostAddresses(Dns.GetHostName()))
                {
                    if (ip.AddressFamily == AddressFamily.InterNetwork && !IPAddress.IsLoopback(ip))
                    {
                        return ip.ToString();
                    }
                }
            }
            catch
            {
                // ignore
            }
            return "127.0.0.1";
        }
    }
}
