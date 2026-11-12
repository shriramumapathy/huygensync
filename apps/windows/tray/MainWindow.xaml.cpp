// UNTESTED: written on Linux, never compiled locally. Part of a WinUI 3 project (see README.md); not built
// by CMake.
#include "MainWindow.xaml.h"

#include "TrayClient.hpp"
#include "pch.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace winrt::HuygenSync::implementation {

MainWindow::MainWindow() {
  InitializeComponent();
  auto client = huysync::tray::TrayClient::connect();
  if (!client) {
    Status().Text(L"The HuygenSync service is not running.");
    return;
  }
  client_ = std::make_unique<huysync::tray::TrayClient>(std::move(client).value());
  Refresh();
}

void MainWindow::Refresh() {
  auto status = client_->call("engine.status");
  if (!status) return;
  Status().Text(winrt::to_hstring(
      "Group latency " + std::to_string(static_cast<int>((*status)["group_latency_ms"].get<double>())) +
      " ms"));
  Devices().Items().Clear();
  if (auto group = client_->call("group.list")) {
    for (const auto& m : (*group)["members"]) {
      Devices().Items().Append(
          box_value(winrt::to_hstring(m["name"].get<std::string>() + "  " + m["state"].get<std::string>())));
    }
  }
}

void MainWindow::OnCalibrate(IInspectable const&, RoutedEventArgs const&) {
  if (client_) (void)client_->call("calibration.start");
  CalibrationProgress().Visibility(Visibility::Visible);
}

}  // namespace winrt::HuygenSync::implementation
