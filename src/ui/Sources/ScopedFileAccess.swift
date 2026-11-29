import Foundation

/// Holds the access granted by an open/save panel or an app-scoped bookmark.
final class ScopedFileAccess {
    let url: URL

    // macOS has already started access for URLs returned by these panels.
    init(selectedURL: URL) {
        url = selectedURL
    }

    private init(startingAccessTo url: URL) throws {
        guard url.startAccessingSecurityScopedResource() else {
            throw CocoaError(.fileReadNoPermission)
        }
        self.url = url
    }

    deinit {
        url.stopAccessingSecurityScopedResource()
    }

    func use<T>(_ operation: (URL) throws -> T) rethrows -> T {
        try withExtendedLifetime(self) { try operation(url) }
    }

    func rememberLibrary(key: String, readOnly: Bool) throws -> ScopedFileAccess {
        let bookmark = try libraryBookmark(readOnly: readOnly)
        let (access, _) = try Self.resolve(bookmark)
        UserDefaults.standard.set(bookmark, forKey: key)
        return access
    }

    static func restoreLibrary(key: String, readOnly: Bool) throws -> ScopedFileAccess? {
        guard let bookmark = UserDefaults.standard.data(forKey: key) else { return nil }
        let (access, stale) = try resolve(bookmark)
        if stale {
            UserDefaults.standard.set(try access.libraryBookmark(readOnly: readOnly), forKey: key)
        }
        return access
    }

    private func libraryBookmark(readOnly: Bool) throws -> Data {
        var options: URL.BookmarkCreationOptions = [.withSecurityScope]
        if readOnly { options.insert(.securityScopeAllowOnlyReadAccess) }
        return try use {
            try $0.bookmarkData(options: options, includingResourceValuesForKeys: nil, relativeTo: nil)
        }
    }

    private static func resolve(_ bookmark: Data) throws -> (ScopedFileAccess, stale: Bool) {
        var stale = false
        let url = try URL(resolvingBookmarkData: bookmark,
                          options: [.withSecurityScope, .withoutUI, .withoutMounting],
                          relativeTo: nil, bookmarkDataIsStale: &stale)
        return (try ScopedFileAccess(startingAccessTo: url), stale)
    }
}
