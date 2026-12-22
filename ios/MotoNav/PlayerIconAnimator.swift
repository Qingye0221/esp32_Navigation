import Foundation
import UIKit

/// 多出行模式动态位置图标控制器（汽车 / 摩托车 / 自行车 / 步行）。
/// 依据当前模式、车速、加速度趋势及航向角变化率选择对应的动画精灵帧。
final class PlayerIconAnimator {
    static let shared = PlayerIconAnimator()

    static let modeCar = 0
    static let modeMoto = 1
    static let modeBike = 2
    static let modeWalk = 3

    private var cache: [String: UIImage] = [:]
    private var lastSpeed: Double = -1
    private var lastSpeedAt: TimeInterval = 0
    private var smoothAccelG: Double = 0

    private var lastBearing: Double = .nan
    private var lastBearingAt: TimeInterval = 0
    private var smoothTurnRate: Double = 0

    private init() {}

    func reset() {
        lastSpeed = -1
        lastSpeedAt = 0
        smoothAccelG = 0
        lastBearing = .nan
        lastBearingAt = 0
        smoothTurnRate = 0
    }

    func defaultKey(mode: Int) -> String {
        switch mode {
        case PlayerIconAnimator.modeMoto: return "ic_player_moto_c"
        case PlayerIconAnimator.modeBike: return "ic_player_bike_idle"
        case PlayerIconAnimator.modeWalk: return "ic_player_walk_idle"
        default: return "ic_player_car_idle"
        }
    }

    func selectFrameKey(mode: Int, speedKmh: Int, bearingDeg: Double, now: TimeInterval = ProcessInfo.processInfo.systemUptime) -> String {
        if speedKmh >= 0 {
            if lastSpeedAt > 0, now > lastSpeedAt {
                let dt = now - lastSpeedAt
                if dt >= 0.15, dt <= 3.0 {
                    let instG = (Double(speedKmh) - lastSpeed) / (3.6 * 9.8 * dt)
                    smoothAccelG = smoothAccelG * 0.65 + instG * 0.35
                    lastSpeed = Double(speedKmh)
                    lastSpeedAt = now
                } else if dt > 3.0 {
                    smoothAccelG = 0
                    lastSpeed = Double(speedKmh)
                    lastSpeedAt = now
                }
            } else {
                lastSpeed = Double(speedKmh)
                lastSpeedAt = now
            }
        }

        if bearingDeg.isFinite {
            if lastBearing.isFinite, lastBearingAt > 0, now > lastBearingAt {
                let dt = now - lastBearingAt
                if dt >= 0.08, dt <= 2.5 {
                    var dh = bearingDeg - lastBearing
                    while dh > 180 { dh -= 360 }
                    while dh < -180 { dh += 360 }
                    smoothTurnRate = smoothTurnRate * 0.65 + (dh / dt) * 0.35
                    lastBearing = bearingDeg
                    lastBearingAt = now
                } else if dt > 2.5 {
                    smoothTurnRate = 0
                    lastBearing = bearingDeg
                    lastBearingAt = now
                }
            } else {
                lastBearing = bearingDeg
                lastBearingAt = now
            }
        }

        switch mode {
        case PlayerIconAnimator.modeMoto:
            let lean = smoothTurnRate * 0.85
            if lean <= -15 { return "ic_player_moto_l2" }
            if lean <= -5 { return "ic_player_moto_l1" }
            if lean >= 15 { return "ic_player_moto_r2" }
            if lean >= 5 { return "ic_player_moto_r1" }
            return "ic_player_moto_c"
        case PlayerIconAnimator.modeBike:
            if speedKmh <= 1 { return "ic_player_bike_idle" }
            let periodMs = min(360, max(130, 420 - speedKmh * 8))
            let seq = ["ic_player_bike_l", "ic_player_bike_m", "ic_player_bike_r", "ic_player_bike_m"]
            let idx = Int((now * 1000.0 / Double(periodMs)).rounded(.down)) % 4
            return seq[(idx + 4) % 4]
        case PlayerIconAnimator.modeWalk:
            if speedKmh <= 0 { return "ic_player_walk_idle" }
            let periodMs = min(280, max(120, 340 - speedKmh * 20))
            let seq = ["ic_player_walk_1", "ic_player_walk_2", "ic_player_walk_3", "ic_player_walk_4"]
            let idx = Int((now * 1000.0 / Double(periodMs)).rounded(.down)) % 4
            return seq[(idx + 4) % 4]
        default:
            if smoothAccelG >= 0.07 { return "ic_player_car_accel" }
            if smoothAccelG <= -0.07 { return "ic_player_car_brake" }
            return "ic_player_car_idle"
        }
    }

    func imageFor(mode: Int, keyOverride: String? = nil, sizePt: CGFloat = 42) -> UIImage {
        let key = keyOverride ?? defaultKey(mode: mode)
        let cacheKey = "\(key)@\(Int(sizePt))"
        if let cached = cache[cacheKey] { return cached }
        guard let raw = UIImage(named: key) else { return UIImage() }
        let target = CGSize(width: sizePt, height: sizePt)
        let renderer = UIGraphicsImageRenderer(size: target)
        let img = renderer.image { _ in
            raw.draw(in: CGRect(origin: .zero, size: target))
        }
        cache[cacheKey] = img
        return img
    }
}
