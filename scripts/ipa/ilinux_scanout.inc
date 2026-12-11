// iLinux publishes the picture here when ILINUX_SCANOUT is set. Unset, this does nothing.
IvmScanout* g_ivm = nullptr;

int ivm_cap_hz(int refresh) {
  if (const char* e = getenv("ILINUX_FPS")) {
    int n = std::atoi(e);
    if (n >= 10 && n <= 240) return n;
  }
  if (refresh >= 10 && refresh <= 240) return refresh;
  return 60;
}

void* ivm_frame_main(void*) {
  std::vector<uint8_t> frame;
  uint64_t sent_hash = 0, scanned_at = 0;
  pthread_mutex_lock(&g_lock);
  uint32_t seen = g_changes - 1;
  pthread_mutex_unlock(&g_lock);
  while (g_ivm) {
    pthread_mutex_lock(&g_lock);
    while (g_changes == seen) pthread_cond_wait(&g_cond, &g_lock);
    const bool power = g_power;
    const int hz = g_refresh_hz;
    pthread_mutex_unlock(&g_lock);
    const int cap = ivm_cap_hz(hz);
    const uint64_t now = now_ms(), gap = 1000 / static_cast<uint64_t>(cap);
    if (now - scanned_at < gap) usleep(static_cast<useconds_t>((gap - (now - scanned_at)) * 1000));
    pthread_mutex_lock(&g_lock);
    seen = g_changes;
    pthread_mutex_unlock(&g_lock);
    scanned_at = now_ms();
    uint32_t w = 0, h = 0;
    const uint64_t hash = scan(&frame, &w, &h);
    if (!hash || hash == sent_hash) continue;
    sent_hash = hash;
    if (ivm_scanout_publish(g_ivm, frame.data(), w, h, power ? IVM_FLAG_PANEL_ON : 0,
                            static_cast<uint32_t>(hz > 0 ? hz : cap)) < 0)
      logf("ikernel: ilinux scanout: publish failed");
  }
  return nullptr;
}

void* ivm_input_main(void*) {
  while (g_ivm) {
    IvmInputEvent ev;
    if (ivm_scanout_pop_input(g_ivm, &ev) != 1) {
      usleep(500);
      continue;
    }
    Input in{};
    in.time_ns = ev.time_ns;
    if (ev.kind == IVM_INPUT_TOUCH) {
      in.kind = Input::kTouch;
      in.a = ev.a;
      in.b = ev.b;
      in.x = ev.x;
      in.y = ev.y;
    } else if (ev.kind == IVM_INPUT_KEY) {
      in.kind = Input::kKey;
      in.a = ev.a;
      in.b = ev.b;
    } else if (ev.kind == IVM_INPUT_SENSOR) {
      in.kind = Input::kSensor;
      in.a = ev.a;
      in.x = ev.x;
      in.y = ev.y;
      in.z = ev.z;
    } else {
      continue;
    }
    if (InputSink sink = g_sink.load()) sink(in);
  }
  return nullptr;
}

void ivm_once_init() {
  const char* path = getenv("ILINUX_SCANOUT");
  if (!path || !*path) return;
  if (ivm_scanout_create(&g_ivm, path, 1600, 3200) != 0) {
    logf("ikernel: ilinux scanout: cannot create %s: errno %d", path, errno);
    return;
  }
  pthread_t thread;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  create_host_thread(&thread, &attr, ivm_frame_main, nullptr);
  create_host_thread(&thread, &attr, ivm_input_main, nullptr);
  pthread_attr_destroy(&attr);
  logf("ikernel: ilinux scanout %s", path);
}

void ivm_arm() {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, ivm_once_init);
}
