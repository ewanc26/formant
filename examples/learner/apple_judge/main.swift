// Asks Apple's on-device foundation model (Apple Intelligence) one prompt and
// prints the reply. Everything runs on this Mac; nothing is sent elsewhere.
//
//   apple_judge "Describe the vowel in 'see' in one sentence."
import Foundation
import FoundationModels

@main
struct AppleJudge {
    static func main() async {
        let arguments = CommandLine.arguments.dropFirst()
        guard let prompt = arguments.first else {
            FileHandle.standardError.write("usage: apple_judge \"prompt\"\n".data(using: .utf8)!)
            exit(2)
        }
        let model = SystemLanguageModel.default
        switch model.availability {
        case .available:
            break
        case .unavailable(let reason):
            FileHandle.standardError.write("Apple Intelligence model unavailable: \(reason)\n".data(using: .utf8)!)
            exit(1)
        }
        do {
            let session = LanguageModelSession()
            let response = try await session.respond(to: prompt)
            print(response.content)
        } catch {
            FileHandle.standardError.write("request failed: \(error)\n".data(using: .utf8)!)
            exit(1)
        }
    }
}
